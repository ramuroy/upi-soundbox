# Security review: backend, device link and firmware

25 December 2026. Independent review, before any hardware or live money exists. Reviewed at commit `c7e01ad`.

- **Read:** the architecture, the protocol and its vectors, decisions UP-020 to UP-026 and UP-034, the backend, the
  firmware, its provisioning tool and release settings, and the ESP-IDF v6.1.1 sources behind those settings.
- **Run:** small programs against the project's own code, and test servers on 127.0.0.1. Nothing was sent to a real
  service. No firmware was built and there is no board.
- **Proven** means a program showed it. **Read** means it follows from the code. **Suspected** is marked as such.
- **Short paths:** backend files such as `link/server.py` are under `backend/src/soundbox/`. `sb_sale.c` is in
  `firmware/components/sale/src/`, `sb_link.c` in `firmware/components/link/src/`.

## 1. Verdict

**Not ready for real money yet. The cryptography is sound; the weak points are around it.**

| Grade | Count | Findings |
|---|---|---|
| Blocker | 1 | S-B1 |
| Major | 4 | S-M1 to S-M4 |
| Minor | 8 | S-m1 to S-m8 |
| Note | 6 | S-n1 to S-n6 |

- **The blocker needs no technical skill.** The Repeat key says "payment received" again, in full, while another
  customer's sale is open.
- I found no way to forge a payment, a device or a server without a key. The proofs, tags and counters match the
  specification, and I recomputed every vector separately.
- Three of the four majors let someone stop the service. The fourth loses the announcement of real payments after a
  database restore.
- Fix S-B1 and S-M1 before the first sale with real money, and S-M2 to S-M4 before the backend is on the internet.

## 2. Blocker

### S-B1. The Repeat key plays a full "payment received" for a sale nobody has paid

- **Where:** `sb_sale.c:581-589`; `firmware/platform/sb_speaker/sb_speaker.c:139-150` and `154-183`.
- **Attacker:** a customer at the counter.
- **Steps:**
  1. Someone pays ₹80. This can be an accomplice, or simply the customer before.
  2. The attacker buys something for ₹80. The shopkeeper enters the amount and the QR appears.
  3. The attacker holds up a phone as if paying, and presses Repeat.
- **Effect:** the speaker plays the success tone and "payment received, 80 rupees". The repeat is marked only in a
  field that the speaker code uses for a log line (`sb_speaker.c:285-287`). Tone, words and amount are the same as the
  first time. The screen still shows the QR, but the shopkeeper is told to listen, not to look.
- It works in every state and has no age limit. The last announcement is kept until a restart.
- **It breaks the project's own rules:** G1 and G2 in the architecture, and rule R2 in
  `firmware/components/sale/include/sb_sale.h:10-12` ("No key ... ever produces a payment announcement"). Lines 50-51
  of the same file then allow it. The threat table (`docs/architecture.md:361`) says nothing remains here.
- **Proven:** sale 1 paid, one hour passes, sale 2 for the same amount is showing its QR, Repeat is pressed. Result:
  a second announcement of kind PAYMENT, amount 8000 paise, with the same six voice clips as the real one.
- **Fix, all three parts:**
  1. Ignore Repeat while a sale is REQUESTING, SHOWING or CHECKING.
  2. Never play the success tone for a repeat. Use the notice tone and start with new words such as "Last payment".
     That needs a new voice clip, so decide it before the voices are recorded.
  3. Forget the last announcement after about two minutes, and show "Last payment, ₹80, 1 minute ago" on the screen.
- **Test to add** in `firmware/host_tests/test_sale.c`: the steps above must give no announcement. A repeat on the
  amount screen must give a clip list and tone that differ from a real payment. The present test `repeat_key`
  (line 1426) expects today's behaviour in every state and has to change.

## 3. Major

### S-M1. After a database restore, real payments are confirmed but never announced

- **Where:** `firmware/components/link/src/sb_link.c:727-734`; `sales/ledger.py:420-434`;
  `store/migrations/0001_initial.sql:24`.
- **Attacker:** none needed. An ordinary restore is enough.
- **Steps:**
  1. A device has handled message 50 and keeps that number for good, even through a factory reset.
  2. The database is restored from a backup in which the next number is 12, or the device is registered in a new
     database, which starts at 1.
  3. A customer pays. The server sends `sale.paid` as message 12.
- **Effect:** the device takes it for an old message, acknowledges it and says nothing. The server then clears it from
  the outbox. This repeats for every payment until the numbers catch up. G3 ("a confirmed payment is never lost") does
  not hold, and customers may be asked to pay twice.
- **Proven end to end:** three sales, database put back to the state after the first, one more sale. The sale is PAID
  on the server, the message is acknowledged, the device made no announcement and still shows the QR. A reconnect
  does not help. The real firmware link code was tested separately and behaves the same.
- **Related:** the device accepts any higher number. After one message numbered 9007199254740991 it ignores
  everything that follows. Only a faulty or hostile backend can send that, but a release device cannot be recovered
  from it by a reset.
- **Fix:**
  - At registration and at each server start, raise `next_msg` to at least the current time in milliseconds. The
    device only needs numbers to grow. Protocol section 6 ("go up by 1") needs new wording.
  - Let the device report its last number in its first authenticated frame, so that the server can log a clash.
  - Write the restore procedure down. `backend/README.md` says how to back up, not how to restore.
- **Test to add** in `backend/tests/test_reliable.py`: back up, sell twice, restore, sell again; the simulated device
  must announce the last sale.

### S-M2. One device that stops reading halts expiry and late-payment checks for every shop

- **Where:** `link/server.py:74-85` and `135-145` (a send has no time limit and holds the session's lock);
  `reconcile.py:76-93` and `sales/service.py:182-196` (the pass waits for that send); `sales/ledger.py:79-82`
  (repeated requests are not rate-limited).
- **Attacker:** someone who has one device's key outside its chip: from a development board or from a leak
  (S-m8). A stolen release device is not enough by itself, because its key stays inside and it runs only signed
  firmware.
- **Steps:** open a sale, send the same `sale.create` again and again, and never read the answers. When the buffers are
  full, the server's send blocks. Let that sale expire.
- **Effect:** the reconcile pass waits for this one device, and no new pass starts until it ends. Meanwhile no other
  shop's sale expires, no old QR is closed, and payments whose notification was lost are not found. Other devices stay
  on "Checking payment...". Notifications from the gateway still work. One key is enough to disturb every shop.
- **Proven:** the pass was still blocked after 335 s, when the test ended. The WebSocket keepalive should have cut the
  connection after 60 s. It does not: on a time-out the installed uvicorn closes the socket politely and waits for the
  unsent data to leave, which never happens.
- Disabling the device does not end the open connection either (S-m3).
- **Fix:**
  1. Give every send a time limit of about 10 s. After that, mark the session closed and forget it.
  2. Do not let the reconcile pass wait for a device. Store the result first, then send from a task per session.
  3. Count repeated `sale.create` in the rate limit, or answer the same `ref` at most once a second.
- **Test to add** in `backend/tests/test_reconcile.py`: a client with a small receive buffer that never reads, plus a
  second shop. Two passes must finish within 15 s.

### S-M3. Unfinished requests can take the backend offline, and one of them blocks a restart

- **Where:** `webhooks.py:25-32` (no time limit on the body); `server.py:18-36` (no limit on connections and no
  shutdown limit).
- **Attacker:** anyone on the internet. No key or account is needed.
- **Steps:** open many connections to `/gw/<adapter>/webhook`, announce 10 bytes and send 1. Requests with unfinished
  headers do the same.
- **Effect:** the process runs out of file descriptors. New devices, gateway notifications and `/healthz` get no
  answer. A new sale needs a free descriptor too, for the call to the gateway (read, not tested). The same weakness
  makes a restart hang: the server waits for the unfinished request without limit.
- **Proven** on a test server limited to 256 descriptors:
  - Both kinds of request were still open after 75 s.
  - With 260 of them, `/healthz` timed out. It answered again 12.7 s after they were closed.
  - With a single one open, the server was still running 40 s after SIGTERM.
- A higher descriptor limit raises the number needed; it does not remove the problem. A hosting platform's proxy may
  hold back unfinished requests. That is not verified for any platform.
- **Fix:**
  1. A 10 s limit around `read_limited`, answered with 408.
  2. `timeout_graceful_shutdown=10` in `uvicorn_config`.
  3. A proxy in front that limits the time for headers and body and the connections per address. uvicorn has no limit
     for headers. Make this a written condition of deployment.
  4. A cap in the application on sockets that have not finished the handshake, per address and in total.
- **Test to add** in `backend/tests/test_process.py`: a request with a missing byte must be closed within 15 s, and
  SIGTERM with such a request open must end the process within 15 s.

### S-M4. The handshake limit locks out honest devices, and with `*` anyone can aim it at a shop

- **Where:** `link/server.py:217-221` (the check comes before `hello`), `226` and `294`; `config.py:46`;
  `backend/.env.example:45-49`.
- **Attacker:** someone on the same public address, such as the shop's guest Wi-Fi or a mobile provider's shared
  address. With the setting `*`: anyone on the internet.
- **Steps:** fail 10 handshakes a minute. For `*`, add the header `X-Forwarded-For: <the shop's address>`.
- **Effect:** the device is refused with 4429 before it can prove its key, and waits 60 s each time. It cannot sell
  while the attacker goes on. Connections that are already open stay up. The comment at lines 286-292 says a correct
  proof is never refused; that is true for the limit per device, not for the limit per address.
- With `*`, uvicorn takes the first address in the header, which the client writes. The attacker can also name a new
  address each time, so the limit never applies to them.
- `*` is not the default. But `.env.example` offers it, and it is the easy choice on a platform whose proxy addresses
  change.
- **Proven:**
  - Ten bad handshakes, then the right key from the same address: closed with 4429.
  - With `*`, an attacker at another address locked out the shop's address, and made 30 attempts without being limited.
  - With the proxy named instead, the shop's device connected.
- **Read:** IPv6 addresses are counted one by one, so an attacker with a normal /64 network has no limit.
- **Fix:**
  1. Read `hello` first and always let a correct proof in. Use the limit only to answer failures.
  2. Remove the `*` advice and refuse `*` in production. Take the address from the right-hand end of the header with a
     setting for the number of proxies, or from the platform's own header.
  3. Count IPv6 by /64.
- **Test to add** in `backend/tests/test_handshake.py`: after ten failures from an address, a correct device from that
  address connects. The present test at line 223 expects the opposite.

## 4. Minor

| # | Finding | Fix |
|---|---|---|
| S-m1 | **The documented development step puts a device key and a Wi-Fi password in a file that git does not ignore.** `firmware/README.md:185` writes `nvs.bin` into the firmware folder. The image is not encrypted. `git check-ignore` confirms that no rule covers it, and the repository is public. `provision.py release` refuses to write inside the repository (lines 109-117); `dev` (96-106) does not check. *Attacker: a reader of the repository. Proven* | Same check in `cmd_dev`, `*.bin` in `firmware/.gitignore`, and `--out local/nvs.bin` in the README. Test: `dev --out` inside the repository fails |
| S-m2 | **A production QR without an amount is accepted.** `gateways/cashfree.py:223-225` compares every `am` it finds; with none there is nothing to compare. The payee is not checked either. The customer could then type any amount. A wrong amount ends as a mismatch alert, not as "paid". *Attacker: customer, and only if the gateway sends such a QR. Proven for the check; what Cashfree sends is unknown* | Require exactly one `am`, equal to the amount, and `cu=INR`. Test with no `am`, two, and `AM` |
| S-m3 | **Disabling a device does not end its connection.** The check is only in the handshake (`link/server.py:263-281`). New sales are refused, but the thief's session stays open and still receives messages. *Attacker: holder of a stolen device. Proven* | Check `enabled` in the reconcile pass and close the session with 4401. Test: connected device, disable, closed within one pass |
| S-m4 | **A device can write control characters to the operator's terminal.** `link/wire.py:184` accepts them in `fw`, and `soundboxctl device list` prints them (`cli.py:149-154`). It can clear the screen or fake lines in the list. Logs are safe because JSON escapes them. *Attacker: holder of one device key. Acceptance proven, printing read* | Printable ASCII only for `fw`. Escape text in `_table`. Test with an escape character |
| S-m5 | **One device can fill the disk.** Every `ota.result` becomes a new row without a limit (`link/server.py:367-379`, `store/queries.py:284`). 2,000 rows were stored in 15 s. *Attacker: holder of one device key. Proven* | Keep the last 20 rows per device, and accept a result only for the version on offer. Limit frames per second for each session |
| S-m6 | **Nothing checks that the NVS key is read-protected.** The firmware checks KEY3 (`firmware/platform/sb_devkey/sb_devkey.c:26-36`), but for KEY4 neither `firmware/platform/sb_store/sb_store.c:22-32` nor ESP-IDF looks at more than the purpose. If the bench step is forgotten, the first start locks that mistake in. *Attacker: holder of the device, only after a bench error. Read* | In a release build, check at start: KEY3 and KEY4 read-protected, Secure Boot on, flash encryption in release mode. Otherwise show a fault. Add a read-back step to the release list |
| S-m7 | **Simulated payments can reach a real counter.** `SOUNDBOX_GATEWAYS` and `merchant add --gateway` both default to `mock` (`config.py:86`, `cli.py:235`). In production there is only a log warning (`server.py:47-50`), and the device announces a mock payment like a real one. *Attacker: anyone with the mock token; otherwise an operator's mistake. Read* | No default for either in production. Refuse `mock` there unless a second setting allows it. Show "TEST" on the device |
| S-m8 | **No way to replace a master key.** After a leak of the database together with the master key, every device can be impersonated. `K_dev` is burnt and all six key blocks are used, so those boards cannot get a new key. The README says that rotation is missing, not what it costs. *Attacker: leaked backup plus environment. Read* | A `soundboxctl master-key rotate` that encrypts all keys again. Keep the master key and the backups in different places. Describe the remaining cost in architecture section 9 |

## 5. Notes

- **S-n1. Old firmware can come back.** The anti-rollback counter is 0 (`firmware/sdkconfig.release:25`), so whoever
  controls the backend can offer any older signed image. Raise the counter with each security fix, and say so in the
  release steps.
- **S-n2. The menu has no PIN.** Anyone at the keypad can open Wi-Fi set-up, change volume and language, or confirm an
  update (`firmware/main/app.c:533-556`). Holding two keys from power-on resets the shop's settings. None of this
  announces a payment. A PIN for set-up would stop someone moving the box to their own network.
- **S-n3. "Its key cannot be read out" (G5) is stronger than the evidence.** The settings stop software, USB and JTAG.
  Voltage glitching and power analysis are not considered. Secure download mode can still write to the flash, and
  flash encryption does not detect old contents that are put back. Say "not by software or over USB".
- **S-n4. Container images are named by tag, not by digest** (`backend/Containerfile:10`, `12`, `29`). Python packages,
  the firmware component and the CI actions are pinned by hash. Pin these too.
- **S-n5. `soundboxctl device add` prints the key on the screen by default** (`cli.py:144-146`), where it stays in the
  terminal's history. Make `--key-out` the normal way.
- **S-n6. The voice pack has a checksum but no signature** (`sb_speaker.c:121`). Changing it on a release board needs
  writes through flash encryption, so there is no practical attack today. Sign it before packs can be updated remotely.

## 6. What stops each attacker

| Attacker | What stops them | Does it hold? |
|---|---|---|
| 1. Customer at the counter | One QR per sale. The amount and the payment ID are checked in one transaction (`sales/ledger.py:274-398`). The device compares the amount again. A notification goes only to the device that owns the sale | **No: S-B1.** Replayed payments, another shop's payment and a wrong amount do not give "paid" |
| 2. On the Wi-Fi, or near during set-up | TLS with four fixed roots, then the HMAC handshake and tagged frames. Set-up uses a WPA2 network with a random 60-bit password, a form token, and requests from its own network only (`firmware/platform/sb_net/sb_portal.c:158-173`) | **Yes** for reading and forging. They can block the connection (S-M4, and radio jamming) |
| 3. On the internet | Gateway signature over the raw body, constant time, with a time window. No admin routes. Database values are always parameters. Unknown, disabled and wrong-key devices get one answer after one delay | **Yes** for forging. **No** for keeping the service up: S-M3, S-M4 |
| 4. With one stolen device | A key per device in a protected block, used only through the HMAC unit. Secure Boot, flash encryption, JTAG off | **On paper**, never tried on a chip. If a key does get out, its holder can disturb every shop: S-M2, S-m5 |
| 5. With a leaked repository, log or backup | A pattern search found no secret in the tracked files, and the git history holds no key file. Logs drop keys and mask payers. Device keys are encrypted with the device ID bound in | **Yes**, with S-m1 as the open door and S-m8 as the cost. A backup shows the sales history |
| 6. Supply side | Hash-pinned packages, component and CI actions. Updates need the signing key, a matching SHA-256 and size, and an offer inside an authenticated frame | **Yes**, apart from S-n1 and S-n4. The signing key must stay offline |

## 7. Cryptography against the specification

| Point | Result |
|---|---|
| Device proof, server proof, session key | Both sides build the same bytes: label, zero byte, device ID, zero byte, server nonce, device nonce (`crypto.py:22-66`, `sb_link.c:24-26`). My separate calculation matches all three vectors |
| Frame tag | Covers the direction, a 64-bit counter and the payload. All three frame vectors match. A frame cannot be sent back, reordered or moved to another connection |
| Session binding | Both nonces go into the session key. A recorded `hello` fails because the server's nonce is new each time |
| Key separation | Three labels under `K_dev`, and another for encrypted storage. A server proof cannot serve as a device proof |
| Comparison | Constant time on both sides: `crypto.py:35`, `sb_link.c:44`, used at 690 and 862. The tag is checked before the JSON is read |
| Randomness | Server: the operating system's source. Device: the hardware generator, read only after Wi-Fi has started. The set-up password and token are made after that too |
| Replayed notifications | Unique event and payment IDs in the database, plus a time window. A second copy changes nothing |
| Vectors in the tests | Used by both sides: `backend/tests/test_vectors.py` and `firmware/host_tests/test_link.c` |

## 8. ESP-IDF options, checked in the v6.1.1 sources

| Option | Result |
|---|---|
| Secure Boot v2, RSA-3072 | On. The first start uses digests that are already burnt and revokes empty slots, so the order in the README is right |
| Flash encryption | AES-256, release mode. The first start also turns off manual encryption and cache use in download mode |
| Digest slot KEY5 | Correct. The chip's own limit is confirmed: this block cannot hold a flash key |
| Download mode | Secure mode: no reading of flash or memory. Writing remains possible (S-n3) |
| JTAG | The first start burns the pad, USB and software-disable fuses |
| Read protection | The first start locks the read-protection bits. A key that is not protected by then stays readable (S-m6) |
| NVS encryption | Key derived through the HMAC unit from KEY4. The firmware refuses to make a key by itself |
| Update check | Signature and secure version are checked before a new image can be started; a failed trial goes back |
| Development key in NVS | A release build refuses it at compile time and at run time |
| Core dump and console | No core dump. Log level is warnings only |

## 9. What holds, and why

- **No announcement without the server.** Only an authenticated `sale.paid` creates one. S-B1 replays it; nothing
  makes a new one.
- **A forged or altered notification is refused** before it is parsed. A valid one counts once, for the exact amount.
- **The device's parsers are careful.** Fixed buffers, checked lengths, strict UTF-8 and numbers, no recursion. I found
  no path to an overflow by reading.
- **Network names from strangers are escaped** on the set-up page, so a hostile network name cannot run a script.
- **The device follows no redirect**, neither for the link nor for an update.
- **An open copy of the shop's network is not joined** when the shop's network has a password.
- **Production refuses to start** without a master key, or with the public development key.
- **The key files of `soundboxctl` and `provision.py`** are created readable by the owner only and are never overwritten.

## 10. Not checked

- **Anything that needs a board:** fuses, Secure Boot and flash encryption in action, random numbers at start-up,
  recovery after a fault. Physical attacks were not assessed.
- **No firmware build.** Release options were read from an existing build's settings and the ESP-IDF sources.
- **Known vulnerabilities** in the pinned packages were not looked up. Add a scheduled dependency check to the CI.
- **Cashfree's real behaviour:** the content of a production QR, and its signature on live traffic. The adapter was
  read and compared with recorded sandbox traffic only.
- **Hosting platforms:** how each proxy treats unfinished requests and `X-Forwarded-For`.
- **Load:** how many honest devices one process can carry.
