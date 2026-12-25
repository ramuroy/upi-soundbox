# Device link protocol, version 1

*Written 25 December 2026. Status: specification, implemented by `backend/` and `firmware/`. The
reasons for each choice are in [`architecture.md`](architecture.md); this page is the exact wire
format, so that the two sides can be written and tested separately.*

The device link is the only channel between a soundbox and the backend. It carries the sale
requests going up and the QR strings and payment confirmations coming down.

**Notation.** `||` joins bytes. `HMAC(k, m)` is HMAC-SHA256 with key `k` over message `m`, 32 bytes
out. Hex is lowercase. All JSON is UTF-8 with no byte-order mark.

---

## 1. Transport

- WebSocket over TLS: `wss://<backend host>/device/v1`.
- The device offers the subprotocol `upisb.v1` in `Sec-WebSocket-Protocol`. The server must select
  it, and the device closes the connection if it doesn't.
- The device validates the server's TLS certificate and host name against the trust store built
  into its firmware. It never connects without TLS.
- The device always opens the connection. The server never connects to a device.
- One connection per device. When a device completes a new handshake, the server closes any older
  connection for the same device with code 4409.

## 2. Keys and identifiers

| Name | Size | Where it lives |
|---|---|---|
| `id`, the device ID | 16 lowercase hex characters (8 random bytes) | Device: NVS. Backend: `devices.id`. Printed on the case label. Not secret. |
| `K_dev`, the device key | 32 random bytes | Device: an eFuse key block with purpose `HMAC_UP`, read-protected, used only through the HMAC peripheral (development builds may keep it in NVS). Backend: stored encrypted. |
| `ns`, the server nonce | 16 random bytes | New for every connection |
| `nd`, the device nonce | 16 random bytes | New for every connection |
| `K_s`, the session key | 32 bytes | Derived on both sides, kept in RAM, dropped when the connection closes |

Both nonces come from a cryptographic random source. On the device that is `esp_fill_random()`
with the radio on.

## 3. Handshake

The handshake uses three WebSocket **text** frames, each one JSON object. No other frame is
accepted before it completes. It must complete within 10 seconds of the WebSocket opening, or the
server closes the connection with code 4408.

```
server → device   {"t":"challenge","ns":"<32 hex>"}
device → server   {"t":"hello","v":1,"id":"<16 hex>","nd":"<32 hex>","proof":"<64 hex>","fw":"<version>"}
server → device   {"t":"welcome","proof":"<64 hex>"}
```

Let `ctx = ASCII(id) || 0x00 || ns || nd` (16 + 1 + 16 + 16 = 49 bytes). Then:

```
device proof  = HMAC(K_dev, "upisb1/device-proof" || 0x00 || ctx)
server proof  = HMAC(K_dev, "upisb1/server-proof" || 0x00 || ctx)
K_s           = HMAC(K_dev, "upisb1/session-key"  || 0x00 || ctx)
```

The three labels are ASCII with no terminator. Because the labels differ, one side's proof can
never be replayed as the other's.

**Server rules**

1. Send `challenge` as soon as the WebSocket opens. This costs no database work.
2. On `hello`: check `v` is 1 and the field formats are valid, look up the device, and compare the
   proof in constant time.
3. If the device is unknown, disabled, or the proof is wrong: wait until 500 ms have passed since
   the `hello` arrived, then close with code 4401. The close reason is the same in all three cases.
4. Otherwise send `welcome` and switch to authenticated frames (section 4).
5. Failed handshakes are rate-limited per source address and per device ID. Over the limit, close
   with code 4429 before reading `hello`.

**Device rules**

1. Reject a `challenge` whose `ns` is not exactly 32 hex characters.
2. On `welcome`: compare the server proof in constant time. If it is wrong, close the connection,
   show "Server not verified", and reconnect with the back-off in section 7. A wrong proof never
   leads to any other action.
3. Then switch to authenticated frames.

`fw` is the firmware version string, at most 32 characters. It is informational. It is covered by
the TLS channel but not by the proof, so the server must not make a security decision from it.

## 4. Authenticated frames

After the handshake every message is one WebSocket **binary** frame:

```
frame = tag (32 bytes) || payload
tag   = HMAC(K_s, dir || seq || payload)
```

- `payload` is one JSON object, at most 4096 bytes.
- `dir` is one byte: `0x44` ("D") for device to server, `0x53` ("S") for server to device.
- `seq` is an 8-byte big-endian counter. Each direction has its own counter. It starts at 0 for
  the first frame after the handshake and goes up by 1 for each frame sent. It is not transmitted:
  the receiver uses its own count of frames received.

**Receiver rules, both sides**

1. A frame shorter than 34 bytes, a payload over 4096 bytes, or a text frame after the handshake:
   close with code 4400.
2. Compute the expected tag with the receiver's own counter and compare in constant time. On a
   mismatch, close with code 4403 and process nothing from that frame.
3. Only after the tag is accepted, parse the JSON. A payload that is not a JSON object with a
   string `t`, or that fails the field rules in section 5: close with code 4400. An unknown `t` is
   ignored (so that a newer peer can add message types).
4. Increase the receive counter by 1 for every accepted frame.

A dropped, repeated, reordered, altered or injected frame makes every later tag wrong, so the
connection ends. A new connection has new nonces and therefore a new `K_s`: frames recorded from
one connection are worthless on another.

## 5. Messages

Every payload has `"t"`, the message type. Amounts are whole **paise** as JSON integers
(₹125.50 is `12550`). Times are whole seconds.

### 5.1 Device to server

| `t` | Fields | Meaning |
|---|---|---|
| `sale.create` | `ref`: 16 hex, chosen at random by the device for each new sale. `amount`: integer, 100 to 10 000 000. | Ask for a QR for this amount. Sending the same `ref` again returns the same sale and never creates a second one. |
| `sale.cancel` | `sale`: the sale ID from `sale.qr` | The shopkeeper pressed Cancel. |
| `ack` | `msg`: integer | The device has handled the reliable message with this number (section 6). |
| `status` | `up`: uptime in seconds. `rssi`: dBm. `heap`: lowest free heap in bytes. `power`: `"default"`, `"1500"` or `"3000"` (the CC reading, UP-008). `reset`: `"poweron"`, `"software"`, `"watchdog"`, `"brownout"`, `"panic"` or `"other"`. `voice`: voice-pack version. | Health report. Sent once after `ready`, then every 5 minutes. |
| `ota.result` | `version`: string. `ok`: boolean. `detail`: string, at most 64 characters. | Result of an update the server offered. |

### 5.2 Server to device

| `t` | Fields | Meaning |
|---|---|---|
| `ready` | `time`: Unix time. `cfg`: object (below). `sale`: `null`, or the device's open sale as `{ "sale", "ref", "amount", "upi", "ttl" }`. | Sent once after `welcome` and after any pending reliable messages. The device may start work. |
| `sale.qr` | `ref`, `sale` (string, at most 40 characters), `amount`, `upi` (the gateway's `upi://` string, at most 512 bytes), `ttl` (seconds left before the sale expires) | Answer to `sale.create`. The device draws `upi` byte for byte. |
| `sale.rejected` | `ref`. `code`: `"amount"`, `"busy"`, `"gateway"`, `"disabled"` or `"rate"`. | The sale was not created. |
| `sale.closed` | `sale`. `reason`: `"expired"`, `"cancelled"` or `"failed"`. | The sale ended without payment. |
| `sale.paid` | `msg`, `sale`, `ref`, `amount`, `late` (boolean), `age` (seconds since the backend confirmed the payment), and optionally `payer` (a masked payer name or address, at most 32 characters). | **Reliable.** A payment is confirmed. `late` is true when it arrived after the sale had already closed. |
| `alert` | `msg`. `code`: `"mismatch"` (a payment arrived whose amount differs from the sale's) or `"orphan"` (a payment arrived that matches no sale of this device). `amount`. | **Reliable.** Something the shopkeeper must look at. Never announced as a successful sale. |
| `ota.offer` | `version`, `url` (https), `sha256` (64 hex), `size` (bytes) | A firmware update is available. |

`cfg` fields: `payee` (the shop name to show, at most 32 characters), `min` and `max` (amount
limits in paise), `ttl` (seconds a sale stays open), `lang` (`"en"`, `"hi"` or `"en+hi"`).

### 5.3 Rules for sales

- **One open sale per device.** A `sale.create` with a new `ref` while a sale is open closes the
  old sale first (reason `cancelled`).
- **The amount must match.** The device shows and announces only an amount that equals the amount
  it asked for. If `sale.qr` or `sale.paid` carries a different amount for that sale, the device
  treats it as an error, shows "Amount mismatch", and announces nothing.
- **The device announces a payment only from `sale.paid`** in an authenticated frame. Nothing
  else, including a lost connection or an expired timer, ever produces a "paid" announcement.
- **Expiry belongs to the server.** The device counts `ttl` down for display only. When its own
  count reaches zero it shows "Checking payment…" until the server says `sale.closed` or
  `sale.paid`. While the link is down it never tells the shopkeeper that a sale was unpaid.

## 6. Reliable messages

`sale.paid` and `alert` must not be lost when the connection drops at the wrong moment.

- The server gives each one a number `msg`. Numbers go up by 1 per device and are never reused.
- The server stores the message before sending it, and keeps it until the device sends
  `{"t":"ack","msg":N}`.
- After each `welcome`, the server first re-sends every unacknowledged message in `msg` order, then
  sends `ready`.
- The device announces the payment, then stores its `msg` in NVS, and only then sends the `ack`. A
  message with a `msg` at or below the stored number is acknowledged again and otherwise ignored.
  So a lost connection or a lost `ack` never causes a second announcement.
- One case is left. If the power fails in the few milliseconds between the announcement starting
  and the number being stored, the device announces that payment again after the restart. Storing
  first would have the opposite fault: a payment could go unannounced without anyone knowing.
- `age` tells the device how old the confirmation is. Up to 600 seconds, the device announces it
  by voice. Older than that, it shows the payment on screen with a short tone and no amount
  announcement, because a late voice announcement would be mistaken for the customer at the
  counter now.

## 7. Keepalive and reconnecting

- The device sends a WebSocket ping every 20 seconds. If no pong arrives within 10 seconds it
  closes the connection and reconnects.
- The server closes a connection that has been silent for 60 seconds.
- Reconnect delays: 1, 2, 4, 8, 15, 30 seconds, then every 30 seconds. Each delay is varied at
  random by ±20%. The delay resets after a connection has stayed up for 60 seconds.

## 8. Close codes

| Code | Meaning | What the device does |
|---|---|---|
| 1000, 1001, 1012 | Normal close, or the server is restarting | Reconnect with back-off |
| 4400 | Malformed frame or message | Reconnect with back-off |
| 4401 | Handshake refused | Show "Device not registered"; retry every 30 s |
| 4403 | Bad tag | Reconnect with back-off |
| 4408 | Handshake timeout | Reconnect with back-off |
| 4409 | Replaced by a newer connection from the same device | Reconnect with back-off |
| 4429 | Rate limited | Wait 60 s, then reconnect |

## 9. Test vectors

Both implementations must reproduce these exactly. They are also in
[`protocol-vectors.json`](protocol-vectors.json) for automated tests.

```
K_dev    = 000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f
id       = "0123456789abcdef"
ns       = a0a1a2a3a4a5a6a7a8a9aaabacadaeaf
nd       = d0d1d2d3d4d5d6d7d8d9dadbdcdddedf

device proof = 71ebcd0e3f82f7bf6ce521cba11d4a91aa7bd8b3fbd3c526392acfe5f877bb97
server proof = 67f7b3155b5f8b6813cf8789cf78c0af471a52b8086c612bf55a11df680ca3f8
K_s          = f90b3c410d76abfdfb6a0b4eb2d3ba550ee59ffcaa2ea43010ca5f3088039df1
```

Frame tags under that `K_s`:

| dir | seq | payload | tag |
|---|---|---|---|
| D | 0 | `{"t":"sale.create","ref":"00112233aabbccdd","amount":12550}` | `3ecd5108d44c80c12691162d6e196b0afcb88ead2961fc380de856ea17872076` |
| D | 1 | the same payload | `07a08f0925634313e465179f7c601f2c38d9b4cb8efd0766235942d2498a0853` |
| S | 0 | `{"t":"sale.paid","msg":7,"sale":"s_01JG0000000000000000000000","ref":"00112233aabbccdd","amount":12550,"late":false,"age":1}` | `8e803a53e18c85df055ad41cd68726f4412041de1adf43a4b18241dd14386297` |

## 10. Changing the protocol

- New message types and new optional fields may be added without a version change. Receivers
  ignore unknown types and unknown fields.
- Anything else (frame layout, key derivation, the meaning of an existing field) needs a new
  version: a new path (`/device/v2`), a new subprotocol name and new labels (`upisb2/…`).
