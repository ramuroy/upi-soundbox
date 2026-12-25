# Architecture

*Written 25 December 2026, changed the same day after three reviews of the software. Backend and firmware
are written after it and run on a PC; nothing here has run on real hardware yet. The decisions behind it
are UP-018 to UP-025, UP-036 and UP-037 in [`decisions.md`](decisions.md).*

This page says how the whole system fits together and why. The exact wire format between the
device and the backend is in [`protocol.md`](protocol.md).

---

## 1. What the system must guarantee

These come from the README's security goals and decisions UP-001, UP-005 and UP-012. Every design
choice below is tested against them.

| # | Guarantee | Where it is enforced |
|---|---|---|
| G1 | The speaker announces a payment only when a licensed gateway has confirmed it. | Backend: signature-checked gateway notification (section 5). Device: authenticated frames only (section 4). |
| G2 | Each payment is announced once, even if the gateway repeats its notification or the connection drops. | Backend: unique keys in the database (section 5.3). Link: numbered, acknowledged messages (protocol section 6). |
| G3 | A confirmed payment is never lost: the shopkeeper hears about it even if the device was offline when it arrived. | Backend outbox, re-sent after every reconnect (section 5.4). |
| G4 | The gateway's API keys never reach the device. | Keys live in the backend's environment only (section 8). |
| G5 | A stolen or opened device gives up nothing that works against other devices, and its key cannot be read out by software or over USB. | Per-device key in a read-protected eFuse block; Secure Boot and flash encryption (section 7). |
| G6 | When anything fails (Wi-Fi, backend, gateway), the device says so plainly and never guesses. It never says "paid" and never says "not paid" without the server's word. | Device sale state machine (section 6.3). |

## 2. Parts of the system

```
                         shop                                   internet
 ┌──────────────────────────────────────────┐
 │ soundbox                                 │   WebSocket over TLS       ┌───────────────────────┐
 │  keypad ─► sale state machine ─► link ───┼──────────────────────────► │ backend (one process) │
 │              │          ▲                │   mutual HMAC handshake,   │  device link          │
 │              ▼          │                │   every frame tagged       │  sales service        │──► gateway API
 │  display (QR)     speaker (voice clips)  │                            │  gateway adapter      │◄── gateway webhook
 └──────────────────────────────────────────┘                            │  SQLite database      │    (signature checked)
                                                                         └───────────────────────┘
 customer's phone ── scans the QR ── pays through any UPI app ──────────────────► gateway
```

| Part | Folder | What it is |
|---|---|---|
| Backend | `backend/` | A Python service: the device link, the sales state machine, gateway adapters, the webhook endpoint and an admin command-line tool. |
| Device simulator | `backend/` (`devsim`) | A program that speaks the device protocol from a PC. It makes the whole flow testable and demonstrable before any board exists. |
| Firmware | `firmware/` | An ESP-IDF project in C for the ESP32-S3. |
| Circuit board | `hardware/main-board/` | The KiCad project and the datasheet library. |
| Case | `case/` | The 3D-printed enclosure: a parametric model in Python, with checks (UP-040). Not printed yet. |

## 3. A sale, step by step

1. The shopkeeper types an amount and presses Enter. The device picks a random 64-bit reference
   `ref` and sends `sale.create` with the amount in paise.
2. The backend checks the amount against the merchant's limits, stores the sale, and asks the
   gateway adapter for a single-use QR for that exact amount with an expiry time.
3. The gateway returns a `upi://pay?…` string. The backend stores it and sends `sale.qr` to the
   device with the seconds left.
4. The device draws the string as a QR code, byte for byte, with the amount and the shop name
   beside it, and starts a countdown.
5. The customer scans and pays in any UPI app.
6. The gateway sends its signed notification to the backend's webhook URL. The backend checks the
   signature on the raw body, then in **one database transaction** records the event, records the
   payment, marks the sale paid and puts a `sale.paid` message in the device's outbox.
7. The backend sends `sale.paid`. The device checks that the sale and the amount are its own,
   shows "Paid ₹125.50" and speaks the amount. When the announcement has been played to its end, it
   stores the message number and acknowledges it.

What happens when a step fails is in sections 5.5 and 6.3.

## 4. The device link

Full detail is in [`protocol.md`](protocol.md). The reasoning:

**WebSocket over TLS, opened by the device (UP-020).**
- The device sits behind a shop router, so it must open the connection. A WebSocket then lets the
  backend push `sale.paid` at once, with no polling.
- One long-lived connection means one TLS handshake per session, not one per sale. On an ESP32-S3
  a TLS handshake takes one to three seconds, which a shopkeeper would feel on every sale.
- It needs nothing but ordinary HTTPS hosting. MQTT would need a broker, which is one more service
  to run and secure.

**Authentication does not rest on TLS alone.**
- TLS proves the server to the device only as far as the certificate authorities can be trusted,
  and most hosting platforms end TLS at their own proxy, so client certificates don't reach the
  application.
- So the device and the backend also prove themselves to each other with the per-device key
  `K_dev`: a challenge-response in both directions, then a session key, then an HMAC tag on every
  frame with a running counter.
- Result: forging a `sale.paid` needs `K_dev`. A rogue Wi-Fi access point, a mis-issued
  certificate or a compromised proxy cannot do it, and a recorded frame cannot be replayed.

**Why a shared key and not public-key signatures.**
- With a signature scheme the device would hold only a public key, so a leaked backend database
  could not be used to forge messages.
- The cost: an Ed25519 library on the device (mbedTLS in ESP-IDF has none), slower verification,
  and a signing key on the backend that needs its own rotation story.
- The shared key is simpler and its one weakness is closed another way: the backend stores every
  device key encrypted under a master key that is not in the database (section 8). Whoever holds
  both the database and the master key already controls the backend.
- On the device, `K_dev` sits in an eFuse block that software cannot read; the HMAC peripheral can
  only use it. Even malicious code running on the device cannot copy the key out.

**One open sale, idempotent requests.**
- A device has at most one open sale. A repeated `sale.create` with the same `ref` returns the
  same sale, so a retry after a dropped connection can't create two QR codes.

## 5. Backend

### 5.1 Stack (UP-019)

- **Python 3.12 or newer**, FastAPI on uvicorn, `httpx` for calls to the gateway.
- **SQLite** in WAL mode on a persistent disk, through Python's own `sqlite3` module. No ORM.
- **One process, one instance.** Device sessions are held in memory, and SQLite has one writer.
  One instance is enough for thousands of devices; at that scale the limit would be reviewed.
- Why: the fewest moving parts that still give real transactions. There is no separate database
  server or message broker to run, secure and pay for.
- Given up: no horizontal scaling and no zero-downtime restart. During a restart of a few seconds,
  devices reconnect and the gateway retries its notifications; nothing is lost (G3).

### 5.2 Modules

| Module | Job |
|---|---|
| `link` | The WebSocket endpoint: handshake, tags, counters, keepalive, one session per device. |
| `sales` | The sale state machine and all database transactions. The only module that changes a sale. |
| `gateways` | One adapter per gateway behind a common interface, plus a built-in mock gateway. |
| `webhooks` | `POST /gw/<adapter>/webhook`: hands the raw body and headers to the adapter for checking. |
| `reconcile` | Background work: expiring sales, closing QRs at the gateway, slow status checks for sales whose notification is overdue, deleting old data (section 10). It waits for no device and no gateway call. |
| `store` | The SQLite schema, migrations and queries. |
| `crypto` | HMAC helpers, constant-time comparison, encryption of device keys at rest. |
| `cli` | `soundboxctl`: create a merchant, register a device, list sales, disable a device, check a sale again, back up the database, change the master key. |
| `devsim` | The device simulator. |

### 5.3 Data and the exactly-once rule

| Table | Holds | Unique key that enforces a rule |
|---|---|---|
| `merchants` | Shop name, gateway, amount limits, enabled flag | |
| `devices` | Device ID, merchant, encrypted key, enabled flag, last seen, next message number | `id` |
| `sales` | Device, `ref`, amount, state, gateway reference, the `upi://` string, times, the gateway's last answer about it, the number of checks without an answer | (`device_id`, `ref`): a retried request can't create a second sale |
| `payments` | Gateway, gateway payment ID, amount, time of the payment, masked payer, sale (may be empty), kind | (`gateway`, `gateway_payment_id`): a payment counts once |
| `webhook_events` | Gateway, event ID, hash of the body, time, outcome | (`gateway`, `event_id`): a repeated notification is recognised |
| `outbox` | Device, message number, payload, time of the payment, time created, time acknowledged | (`device_id`, `msg`) |

A gateway notification is handled like this:

1. Read the raw body. Ask the adapter to verify the signature. If it fails, answer 401 and stop.
2. Begin a transaction that takes the write lock at once.
3. Insert the event into `webhook_events`. If the unique key rejects it, the event was handled
   before: commit and answer 200.
4. Insert the payment. If the unique key rejects it, the payment is already counted: skip to 6.
5. Find the sale by the gateway reference and apply the rule in section 5.5. Insert the device
   message into `outbox` with the device's next message number.
6. Commit, then answer 200. Only then try to send the outbox message to the device.

If the process dies before the commit, nothing happened and the gateway retries. If it dies after
the commit, the outbox row is on disk and is sent on the device's next connection.

### 5.4 Sale states

```
              sale.create                 signed notification, amount matches
   (none) ─────────────────► OPEN ─────────────────────────────────────────────► PAID
                              │
                              ├── ttl runs out, checked ─────► EXPIRED ──┐
                              ├── sale.cancel / new create ──► CANCELLED ├── a payment still arrives ──► PAID_LATE
                              └── gateway call fails ────────► FAILED    ┘
```

- `OPEN` is the only state in which a QR is shown.
- When a sale leaves `OPEN` without payment, the backend asks the gateway to close the QR, if the
  gateway has such a call.
- A sale is paid by the gateway's signed notification (UP-001). If no notification has arrived by
  the time the sale would expire, `reconcile` asks the gateway's status API, over the backend's own
  authenticated API connection, before closing it. While the gateway says that a payment is pending,
  it asks again for up to about 90 seconds; the device shows "Checking payment…" and Cancel still
  works. It asks a few more times at long intervals afterwards. This follows NPCI's limit on status
  checks (payment-gateways report, section 6, item 4).
- The device is told what is known, not more: `expired` only when the gateway has answered that the
  sale was not paid, and `unknown` when it could not say. After a reconnect, `ready.closed` names the
  sale that closed last, so the device never has to guess from a sale that is merely missing.

### 5.5 Payments that don't fit (UP-021)

| Case | What the backend does | What the device does |
|---|---|---|
| Payment arrives after the sale expired or was cancelled | Sale becomes `PAID_LATE`. `sale.paid` with `late: true`. | Shows and says "Late payment received" with the amount, in a different tone from a normal sale. The shopkeeper decides what to do. |
| Payment amount differs from the sale amount | Payment stored with kind `mismatch`. The sale is not marked paid. `alert` with code `mismatch`. | Shows "Amount mismatch, check with customer". No success announcement. |
| Payment matches no sale of any device | Payment stored with kind `orphan`. Logged for the operator. | Nothing, unless the gateway reference names a device; then `alert` with code `orphan`. |
| Same notification delivered again | Recognised by its event ID. Answer 200, do nothing. | Nothing. |

- **No automatic refunds in version 1.** A refund moves money and each gateway does it
  differently. Late and mismatched payments are flagged in the database and on the device; the
  shop refunds through the gateway's own dashboard. Automatic refunds can be added per gateway
  once a real gateway is live.

### 5.6 Gateway adapters (UP-025)

Each adapter implements five operations:

| Operation | Purpose |
|---|---|
| `create_qr(sale)` | Returns the gateway reference, the raw `upi://` string and the expiry time. |
| `close_qr(reference)` | Stops a QR from being paid, where the gateway allows it. |
| `verify_webhook(headers, raw_body)` | Checks the signature and returns the payment events inside, or refuses. |
| `fetch_status(reference)` | Asks the gateway for the state of one QR. |
| `simulate_payment(reference)` | Sandbox only: triggers a test payment. Refused outside test mode. |

- **The mock adapter** is a small fake gateway inside the backend, for tests and for demos without
  any account. Its `upi://` strings use a payee address that no UPI app can resolve, so a real
  phone that scans one cannot send money anywhere. Its notifications are signed with HMAC-SHA256
  and travel through the same webhook endpoint as a real gateway's would.
- **The real adapter** is written for the gateway chosen from
  [`research/gateway-sandboxes.md`](research/gateway-sandboxes.md) (UP-012).
- Every adapter records the byte length of each `upi://` string. The display needs at most
  192 bytes to keep 0.72 mm QR modules (UP-014). Longer strings still work but at smaller modules,
  and the backend logs a warning.

### 5.7 Hosting

The backend needs: HTTPS with WebSocket support, one always-on instance, and a persistent disk for
the SQLite file. It ships as a container image, so any host with those three will do. **Which host
to use is the owner's choice** (it has a monthly cost) and is not decided here.

- **Real payment data has to be hosted in India,** backups included (UP-039). A server elsewhere, such as
  Singapore, is for the sandbox only.
- **One server per database.** A second one refuses to start, so a new version starts only after the old one
  has stopped.

## 6. Firmware

### 6.1 Platform (UP-024)

- **ESP-IDF, in C**, built for the ESP32-S3-WROOM-1-N16. No Arduino layer.
- Why: Secure Boot v2, flash encryption, the HMAC peripheral, A/B updates with rollback and the
  watchdogs are all first-class in ESP-IDF, and it is the vendor's supported route.

### 6.2 Components

The firmware is in two halves:

- **Logic, without hardware calls** (`firmware/components/`), compiled and tested on a PC: amount
  entry, key debouncing, QR layout, screens, menu, clip sequence, sound samples, the order and the end
  of announcements, device link, sale state machine, set-up steps, power class, update rules, which
  time to believe, which protection a release device must have.
- **Hardware and system services** (`firmware/platform/`): panel, amplifier, key pins, USB source
  sensing, Wi-Fi and set-up page, WebSocket over TLS, storage, device key, updates, watchdogs.

The full lists, the tasks and which one may call what are in
[`firmware/README.md`](../firmware/README.md). The whole firmware also runs in an emulator against
the real backend. Until a board exists that is the only testing possible, and it stays useful
afterwards.

### 6.3 Sale state machine on the device

| State | Screen | Leaves when |
|---|---|---|
| `IDLE` | Amount entry | Enter with a valid amount → `REQUESTING`. An amount without a key for 5 minutes is cleared |
| `REQUESTING` | "Getting QR…" | `sale.qr` → `SHOWING`. `sale.rejected` → `ERROR`. No answer in 10 s → `ERROR` ("Server not reachable") |
| `SHOWING` | QR, amount, shop name, countdown | `sale.paid` → `PAID`. `sale.closed` → `CLOSED`. Cancel key → sends `sale.cancel`, stays until the server answers. Countdown reaches zero → `CHECKING` |
| `CHECKING` | "Checking payment…", for as long as the server needs (about 90 s at most) | `sale.paid` → `PAID`. `sale.closed` → `CLOSED`. Cancel key as in `SHOWING`. After a reconnect, `ready` without this sale → `CLOSED` |
| `PAID` | "Paid ₹…" and the voice announcement | 5 s or any key → `IDLE`. If it was not heard, or the payment is older than 10 minutes: only a key |
| `CLOSED` | "Not paid: expired", "Not paid: failed" or "Cancelled" | 3 s or any key → `IDLE` |
| `CLOSED`, reason `unknown` | "Not confirmed", "Check before you ask again" | Any key → `IDLE`. Never by itself |
| `ERROR` | The reason, in words | 30 s or any key → `IDLE`. If it is about a payment that did arrive: only a key |

- **A digit or "." on `PAID`, `CLOSED` or `ERROR`** is the first key of the next amount. Every other key
  only leaves the screen.
- **If the link drops while a QR is showing**, the QR stays up (the customer may already be paying)
  with a "Reconnecting…" line. The device does not go back to `IDLE` on its own, and it never
  shows "not paid" until the server has said so (G6). If the server no longer lists the sale and does
  not say how it ended, the screen says "Not confirmed".
- **If the device restarts during a sale**, it learns the open sale from `ready` and shows it
  again, and any `sale.paid` it missed is re-sent first.
- **Keys:** 0–9, ".", Clear, Enter, Cancel, Repeat and Menu (volume, language, Wi-Fi set-up, device
  information).
- **Repeat cannot be taken for a new payment.** It works in `IDLE`, `PAID` and `CLOSED` only, for two
  minutes after the payment. It has the notice tone and its own words, "Last payment", and the screen
  shows the amount and how long ago it was. If the voice pack lacks those words, the tone is alone.
  A payment that arrives goes ahead of it.
- **A payment that comes while another screen is up** is a notice over that screen for 8 seconds. If it
  was not heard, is older than 10 minutes, or is an alert, the notice stays until Enter.
- **A test gateway** (`cfg.test`): "TEST" on every screen of a sale, the notice tone, and "Test" before
  the words. After a start nothing is announced before `ready` has said whether it is one.

**When a payment counts as handled.** Only when the speaker has played the announcement to its end.
Then the message number is stored and acknowledged (protocol section 6). A restart that the device
plans itself waits up to 15 seconds for the end.

**A speaker or a supply that fails** must not stop the shop, and must not hide a payment:
- A sound that does not start or is cut short is tried three times. Then the payment stays on the
  screen with "No sound" until a key confirms it.
- On a weak charger the sound itself can cause the restart, and the payment is announced again: this
  could go on for ever. So a note is written to flash before each sound and taken back after it. A note
  found at start-up means "restarted during a sound". After the first one the careful limits apply,
  after the second the lowest volume with the backlight off, and after the third there is no sound: the
  payment is on the screen until a key confirms it.
  A sound that is heard on a strong charger clears the note. So does switching the device off and on
  while no sound plays: the sound then gets a new chance.

### 6.4 Screen and voice

- **QR screen.** The panel is 240 × 320. A version-8 QR is 49 modules plus a 4-module quiet zone
  on each side: 57 modules × 4 pixels = 228 pixels square. That is 71% of the screen height,
  above the 60% that NPCI's brand guideline asks for, and leaves 92 rows for "Scan & Pay with any
  UPI app", the amount and the shop name. No NPCI or UPI logo is stored in this repository.
- **Voice.** Amounts are spoken from recorded word clips, not synthesised on the device.
  English uses about 35 clips; Hindi needs a clip for each number from 1 to 99. Clips are 16 kHz
  16-bit mono in a voice-pack partition with an index and a checksum.
- **If the firmware or the voice pack is damaged**, the device still shows the payment on screen
  and plays a built-in tone generated in code. The same goes for a sentence with a missing word: it is
  played whole or not at all.

### 6.5 First-time set-up (UP-022)

Two different things are set up, at two different times.

**At the bench, once per device (by whoever builds it):**
1. Generate the device ID and `K_dev` on the PC.
2. Register them with the backend (`soundboxctl device add`).
3. Write the device ID and backend host name to NVS, and burn `K_dev` into its eFuse block.
4. For release builds, burn the signing-key digests and the NVS key as well, **before the first
   start**. The first start then switches on Secure Boot and flash encryption by itself.

The exact steps are in [`firmware/README.md`](../firmware/README.md), "Release builds".

Burning eFuses cannot be undone. Development builds keep `K_dev` in NVS so that a board can be
re-used; that mode is a compile-time option and prints a warning on the screen at start-up.

**In the shop, by the shopkeeper: Wi-Fi.**
1. With no Wi-Fi stored (or from Menu → Wi-Fi), the device starts its own access point with a
   random password and shows a Wi-Fi QR code for it.
2. The shopkeeper scans the QR with the phone's camera, which joins that access point.
3. The device shows a second QR with the address of its set-up page. The page lists nearby
   networks and takes the password.
4. The device joins the shop's Wi-Fi, confirms it can reach the backend, and turns its access
   point off.

- Why this way: it needs no app and works on any phone. The keypad has no letters, so typing a
  Wi-Fi password on the device is not practical.
- The access point's password is new each time and is only ever shown on the device's own screen,
  so only someone standing at the device can use it.
- The form carries a random token that is only in the page, and the page answers only callers on
  the device's own access point.
- The network is stored as soon as the device has an address on it, even if the backend does not
  answer: the shop's internet may be down that day.
- Opened from the menu, set-up closes after 10 minutes without use. With no Wi-Fi stored it stays
  open, because the device can do nothing else.
- A network that was stored is never given up: the device goes on trying it, with set-up open or not.
- **Factory reset:** Clear and Enter held for 8 seconds from power-on. It erases the Wi-Fi and menu
  settings, and keeps the device's identity and the number of the last payment message.

### 6.6 Updates (UP-023)

- **Firmware.** Two application slots. The backend offers an update in an authenticated
  `ota.offer` with the image's SHA-256. The device downloads over HTTPS into the unused slot,
  checks the hash and the Secure Boot signature, and restarts into it.
- **Rollback.** A new image must complete a device-link handshake within 5 minutes of its first
  start. If it doesn't, the bootloader goes back to the previous slot. That can be the shop's internet
  and not the image, so the same version is tried again: it is refused after 3 trials with a working
  network, or 6 in all. An anti-rollback counter in eFuse stops an attacker installing an older,
  vulnerable image; it must be raised with every security fix.
- **When.** Never during a sale or an announcement, and only after the shopkeeper confirms in the
  menu, or between 03:00 and 04:00 Indian time after 10 idle minutes. Cancel stops a download, and it
  does not start again by itself before the next night.
- **Voice pack.** Two slots as well. Of the packs whose checksum is right, the device plays the one
  with the higher version. The protocol has no message for sending a new pack yet, so packs are
  written at the bench.

### 6.7 The time

- The board has no clock battery, and a certificate can only be checked with a date. The device starts
  from the day of its build or the last time the backend gave, whichever is later.
- **NTP** is asked first, for up to 5 seconds. Its answer is not authenticated, so one that lies before
  that starting point is not used.
- **A server certificate that is "not valid yet"** is usually a sign that the device's clock is behind.
  If that is the only fault in the whole chain, the clock is moved to the first day of the
  certificate. The connection is still refused; the next one is checked in full. Meanwhile the screen
  says "Clock not set". No check is ever left out.
- **`ready.time`** is authenticated and wins over both.

### 6.8 What a release device checks at start

Before it opens its storage, a release build checks that Secure Boot is on, flash encryption is in
release mode, and the key blocks of `K_dev` and of the NVS key are read-protected. If one is missing,
the screen names it and the device does not sell. So a mistake at the bench is found before the shop.

## 7. Device security

| Measure | What it stops |
|---|---|
| Secure Boot v2 | Running firmware that the project's signing key did not sign |
| Flash encryption (release mode) | Reading the firmware, Wi-Fi password and NVS out of the flash chip |
| `K_dev` in a read-protected eFuse block, used through the HMAC peripheral | Copying a device's identity, even with code running on the device |
| NVS encryption | Reading stored settings from a flash dump |
| ROM download mode set to secure; JTAG disabled | Re-flashing or debugging a deployed device over USB |
| Watchdogs never disabled (UP-009) | A hung device staying hung |

- **eFuse key blocks.** The ESP32-S3 has six, and all are used: KEY0 the digest of the signing key,
  KEY1 and KEY2 the 256-bit flash-encryption key, KEY3 `K_dev`, KEY4 the NVS key, KEY5 the digest
  of a spare signing key, so the first can be replaced. The order matters: KEY5 cannot hold a
  flash-encryption key on this chip, and the first start revokes every digest slot that is still
  empty. None of this has been tried on a chip yet.
- **The signing key** for firmware lives offline with the owner. It is never in this repository
  and never on the backend.

## 8. Secrets

| Secret | Where it lives | Never |
|---|---|---|
| Gateway API key and webhook secret | Backend environment (the host's secret store, or a local `.env` that git ignores) | On a device, in the repository, in a log |
| Master key that encrypts device keys in the database | Backend environment | In the database |
| `K_dev` for each device | Device eFuse; backend database, encrypted (AES-256-GCM, with the device ID bound in) | In a log, in plain text at rest |
| Firmware signing key | Offline with the owner | On the backend, in the repository |
| Shop Wi-Fi password | Device NVS, encrypted | Sent to the backend |

The repository has secret scanning and push protection on (UP-004), and `.gitignore` covers
`.env` and key files.

## 9. Threats and answers

| Threat | Answer | What remains |
|---|---|---|
| A customer shows a fake "payment successful" screen | The shopkeeper listens for the device, which speaks only on the gateway's signed notification (G1) | None, as long as the shopkeeper waits for the announcement |
| Someone covers the shop's QR with their own sticker | There is no sticker: each QR is drawn on the screen for one sale and expires | None |
| An attacker on the shop Wi-Fi, or a rogue access point | TLS, then the HMAC handshake and tagged frames (section 4) | They can block the connection. The device then shows "offline" and announces nothing |
| Someone on the shop's own network fails handshakes on purpose, to have the shop's address locked out | The limit only chooses the answer to a failure. A correct proof is never refused. Behind a proxy the address is taken from the end of the header that the proxy wrote | If the server does not know about its proxy, everybody shares one address, and one attacker can crowd out waiting handshakes (`backend/README.md`, "Behind a proxy") |
| Many unfinished requests or handshakes are opened against the backend | Every request has 15 seconds in all, a body 10, a handshake 10. Of the unfinished ones only the newest 200 are kept | A real flood still needs the hosting platform's protection |
| A forged notification sent to the webhook URL | The gateway's signature is checked on the raw body; repeats are recognised by event ID | Depends on the gateway's scheme; recorded per adapter |
| A gateway QR without an amount, or for another one | Refused before it reaches the device: exactly one amount, the sale's, in rupees | None |
| Payments of the mock gateway on a real counter | Production refuses the mock gateway without a second setting. The device marks every sale and announcement as a test | None, unless somebody sets both on purpose |
| A recorded `sale.paid` is replayed | Frame counters and per-connection session keys; message numbers on the device | None |
| A device is stolen | Its key can't be read out by software or over USB, and works for that device only; the operator disables the device in the backend, which also ends its open connection | The thief can see that shop's sale requests fail |
| Someone has one device's key outside its chip and misuses the link | A device that does not read is cut off after 10 seconds, and nothing waits for it. Repeated questions, frames per second and stored reports are limited | They can make sales in that one shop's name until the device is disabled |
| Malicious firmware is flashed | Secure Boot refuses to run it; download mode is restricted | A development build with these features off is not protected, and says so on screen |
| The backend database or a backup leaks | Device keys are encrypted with a key that is not in the database; payer details are stored masked and deleted after 400 days | Sale history is exposed |
| The database **and** the master key leak | Keep them in different places. `soundboxctl master-key rotate` encrypts all keys anew, which protects later copies | **Every device can be impersonated, for good.** `K_dev` is burnt into the chip and all key blocks are used, so the devices need new boards |
| The database is lost or put back to an older state | Checked backups while the server runs. Message numbers come from the clock, so the devices go on announcing | Sales after the backup are only in the gateway's records |
| The backend itself is taken over | Nothing in the device can detect this | The backend is the root of trust. It is kept small, with no admin web interface |
| The customer pays twice, or pays an expired QR | Single-use QR at the gateway; late payments flagged (section 5.5) | Refunds are manual in version 1 |

## 10. What data is kept

- **Kept:** sale amount and times, gateway references, a masked payer name or address, device
  health reports.
- **Not kept:** full payer UPI addresses or bank details, Wi-Fi passwords, anything typed that
  did not become a sale.
- **Deleted after 400 days** (a setting, at least 366): payer names, acknowledged messages and handled
  notifications. Sales and amounts stay. Backups have to be deleted by the same rule; nothing does that by itself.
- Raw gateway notification bodies are not stored, only their SHA-256, so a notification can be
  recognised again without keeping the payer's details.

## 11. Testing without hardware

| Level | What runs | What it proves |
|---|---|---|
| Unit tests, backend | Each module on its own | State machine, signature checks, exactly-once handling |
| End-to-end, backend | The backend, the mock gateway and the device simulator in one test run | A full sale, and every failure case in sections 5.5 and 6.3 |
| Protocol vectors | Both sides against `protocol-vectors.json` | The firmware and the backend agree on every byte |
| Unit tests, firmware logic | The hardware-free components compiled for a PC | Amount entry, voice clip sequences, QR encoding, the sale state machine |
| Fuzz tests, firmware logic | Random and changed input for the parsers and state machines, compared with a model | No crash, and the rules hold for input nobody thought of |
| Firmware build | The full firmware compiled for the ESP32-S3 | It builds and fits the partitions. It does not prove the hardware works |
| Emulator | The real firmware in QEMU against the real backend with the mock gateway | Sales, power cuts, false servers, set-up and updates work together. No Wi-Fi, screen, sound or key drivers |

Real-hardware tests (the display, audio level, keypad feel, Wi-Fi range, USB power behaviour, ESD)
can only start when a board exists. Until then every hardware claim in this repository is a paper
result and is labelled as one.

## 12. Open points

| Point | Who or what settles it |
|---|---|
| Which live gateway | The owner (UP-012). Cashfree's sandbox is the first adapter (UP-026) |
| Where the backend is hosted | The owner (monthly cost). In India for real payments |
| Voice recordings: synthesised voice or a human recording, and their licence | Researched ([`research/voice-sources.md`](research/voice-sources.md)); the owner chooses by ear. Placeholders until then |
| Hindi text on the screen (needs Devanagari shaping) | Version 1 shows English text and speaks English and Hindi |
| Automatic refunds for late payments | After a real gateway is live |
