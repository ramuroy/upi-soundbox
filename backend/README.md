# soundbox backend

The server side of upi-soundbox. It does three jobs:

1. It keeps one authenticated WebSocket link to each soundbox (`docs/protocol.md`).
2. It asks a payment gateway for a single-use UPI QR for each sale.
3. It takes the gateway's signed payment notification, records it once, and tells the right
   device once.

It also holds a mock gateway, a Cashfree adapter and a device simulator, so the whole flow runs on one laptop with
no gateway account and no hardware.

The design is in `../docs/architecture.md`. The wire format is in `../docs/protocol.md`. This
README only says how to run what is here.

## Status

Read this first.

- **Nothing here has run against a live payment gateway.** The Cashfree adapter was written from
  recorded sandbox traffic and is tested against those recordings. The adapter itself has not yet
  talked to Cashfree, neither sandbox nor production.
- **Nothing here has run against real hardware.** The only device is the simulator in this folder.
- The mock gateway's QR cannot be paid, and neither can the QR shown with the Cashfree sandbox.
  The mock's payee address is `mock@upisb.invalid`, which no UPI
  app can resolve. "Payment" means a signed HTTP request the mock sends to the backend.
- The test suite passes (see "Tests"). It covers the guarantees G1 to G6 of the architecture.
- Two independent reviews were made at commit `c7e01ad`: security
  (`../docs/reviews/2026-12-25-security-review/`) and correctness (`reviews/2026-12-25-correctness/`).
  Each folder has a resolution file that says what was changed and what is still open. The changed
  code has not been reviewed again.

## What you need

- Linux or macOS.
- [uv](https://docs.astral.sh/uv/). It installs Python 3.13 and the dependencies.
- Optional: podman, to build the container.

## Run it locally with the mock gateway

All commands run in this folder (`backend/`).

```sh
uv sync
cp .env.example .env
```

`.env.example` sets `SOUNDBOX_ENV=dev`. In dev mode missing secrets fall back to public
constants in the code. That is for a laptop only. `.env` is ignored by git; keep it that way.

Create a shop and a device:

```sh
uv run soundboxctl merchant add --name "My Shop"
uv run soundboxctl device add --merchant 1 --key-out device.key
```

The first uses the mock gateway, which is the default outside production. The second prints the
device ID and writes the device key to `device.key` (mode 0600, ignored by git). Start the server:

```sh
uv run soundbox-server
```

It listens on `http://127.0.0.1:8000`. Check it:

```sh
curl http://127.0.0.1:8000/healthz
```

## Run the simulator and see a full sale

In a second terminal, with the server running:

```sh
uv run soundbox-devsim --id <device id> --key-file device.key
```

Then:

1. Type an amount in rupees, for example `125.50`, and press Enter.
   The simulator asks the backend for a sale and draws the QR in the terminal.
2. Type `p` and press Enter. This plays the customer: it calls `POST /mock/pay`, the mock
   gateway sends its signed notification to `/gw/mock/webhook`, and the backend tells the device.
3. The simulator prints `[screen] TEST  PAID: Paid ₹125.50` and
   `[speaker] Test. Received one hundred twenty five rupees and fifty paise`. "TEST" is there because the
   mock gateway moves no money.

Other keys: `c` cancels the sale on screen, `q` quits. If the server is not on port 8000, add
`--url http://127.0.0.1:<port>` (the base address, not the WebSocket path).

To run one sale without typing:

```sh
uv run soundbox-devsim --id <device id> --key-file device.key --demo 125.50
```

It exits with 0 if the payment was announced.

Look at what was recorded:

```sh
uv run soundboxctl sale list
uv run soundboxctl payment list
```

Things to try: stop the simulator while a QR is shown, pay with
`curl -X POST -H "Authorization: Bearer insecure-dev-mock-pay-token" -H "Content-Type: application/json" -d '{"reference":"<tr value from the upi string>"}' http://127.0.0.1:8000/mock/pay`,
then start the simulator again. The payment is announced when it reconnects, once. Add
`--state-file sim.state.json` so the simulator remembers its last message number across restarts,
as the real device does in flash.

## Cashfree

The adapter uses Cashfree's Payment Gateway: one order and one UPI QR attempt per sale. Findings
and transcripts are in `../docs/research/gateway-sandboxes.md`.

```sh
SOUNDBOX_GATEWAYS=mock,cashfree
SOUNDBOX_CASHFREE_ENV=sandbox
SOUNDBOX_CASHFREE_APP_ID=<your test App ID>
SOUNDBOX_CASHFREE_SECRET_KEY=<your test secret>
SOUNDBOX_PUBLIC_URL=https://<address Cashfree can reach>
```

Then create the shop with `soundboxctl merchant add --name "My Shop" --gateway cashfree`.
Notifications go to `<SOUNDBOX_PUBLIC_URL>/gw/cashfree/webhook`; nothing has to be set in
Cashfree's dashboard. If the address is not `https://`, the sandbox works without notifications and
a payment is found only when the countdown ends.

What to know:

- **In the sandbox the device shows a stand-in QR.** Cashfree's sandbox QR holds an `https://`
  link to a simulator page. The device accepts only `upi://` strings, and that rule stays. So the
  device gets `upi://pay?pa=cashfree-sandbox@upisb.invalid&...` with our sale ID in `tr`. No UPI app
  can pay it. The adapter's `simulate_payment` plays the customer.
- **In production a QR that is not `upi://` fails the sale.**
- **The countdown is at most 140 seconds,** whatever the shop's `--ttl` says. Cashfree lets a
  payment attempt live 3 minutes at most. We ask for 170 seconds, to allow for clock differences,
  and stop the countdown 30 seconds before that, because the one attempt watched to its end stopped
  26 seconds early. So the shortest `--ttl` for this gateway is 120, which gives 90 seconds.
- **In production the QR must hold exactly one amount, the sale's, in rupees.** If Cashfree's
  production QR has no amount, every sale fails until this is decided again: the customer would
  have to type it.
- **Cancelling does not stop a customer who already has the QR open.** Their payment is recorded
  and announced as a late one.
- **Each payment is notified twice** by Cashfree and counted once, by its `cf_payment_id`.
- **Notifications up to an hour old are accepted.** Cashfree repeats a failed one after 2, 10 and 30
  minutes and does not say whether the repeat has a new timestamp. An old notification cannot do
  harm: its payment is either counted already or was missed.
- **Production mode** needs `SOUNDBOX_ENV=production`, a public `https://` address, an App ID that is
  not a test one, and `SOUNDBOX_CASHFREE_CUSTOMER_PHONE`. Cashfree also has to enable the QR channel
  for the account.

One real sandbox sale with your own keys (opt-in, no money moves):

```sh
export SOUNDBOX_CASHFREE_ENV=sandbox
export SOUNDBOX_CASHFREE_APP_ID=<your test App ID>
read -rs SOUNDBOX_CASHFREE_SECRET_KEY && export SOUNDBOX_CASHFREE_SECRET_KEY
uv run python tools/cashfree_sandbox_sale.py
```

It prints `PASS` and exits with 0 if the payment was found. Without sandbox keys it does nothing.

## Tests

```sh
uv run pytest
uv run ruff check
uv run ruff format --check
uv run python tools/fault_injection.py   # slow: breaks the code on purpose, see below
```

The tests start the real ASGI app on a local port, connect the device simulator over a real
WebSocket and pay through the real webhook route. Some start the server as a separate process
and kill it. They make no network calls except to `127.0.0.1`. The full run takes about four
minutes.

| File | What it checks |
| --- | --- |
| `test_vectors.py` | `docs/protocol-vectors.json`, byte for byte |
| `test_crypto.py`, `test_wire.py` | proofs, tags, key wrapping, message field rules |
| `test_handshake.py` | wrong proof, unknown and disabled devices (same answer, same delay), malformed hello, timeout, limits on failures and on waiting connections, client address behind a proxy, second connection replaces the first |
| `test_frames.py` | tampered, replayed, dropped, reordered, reflected, text and oversize frames |
| `test_sales.py` | idempotent create, one open sale per device, limits, expiry, cancel, cancel racing a payment |
| `test_webhooks.py` | signatures on raw bytes, stale timestamps, duplicates, concurrent copies, mismatch, late and orphan payments |
| `test_reliable.py` | paid while offline, re-send until acknowledged, crash between commit and send |
| `test_reconcile.py` | status check before expiry, later checks, closing QRs |
| `test_status_checks.py` | how often the gateway is asked: pending, silent, long outages, a stop half-way |
| `test_told_the_truth.py` | what the shopkeeper is told: old payments, `unknown`, `ready.closed`, "TEST" |
| `test_message_numbers.py` | message numbers after a restore, a new registration and a clash |
| `test_clock.py` | a clock that is set back or ahead |
| `test_slow_and_stuck.py` | slow gateways, a full disk, devices that do not read, unfinished requests |
| `test_backup.py` | backup, restore, a new master key, one server per database, an old database |
| `test_retention.py` | what is deleted after the retention time, and what stays |
| `test_e2e.py` | whole sales through simulator, backend and mock gateway |
| `test_devsim.py` | the device's own rules, against a fake or hostile server |
| `test_gateways.py` | the mock gateway and the adapter interface, with a second adapter |
| `test_cashfree.py` | the Cashfree adapter against recorded sandbox answers (`fake_cashfree.py`, `recorded/`), alone and through the whole backend |
| `test_cli.py` | `soundboxctl` |
| `test_logging.py` | no key, proof, tag, signature or full payer address in any log line |
| `test_security.py` | constant-time comparisons, limiter, attacks that cross module boundaries |
| `test_random.py` | seeded random sequences of sales, payments, drops and restarts, checked against a model |
| `test_process.py` | the programs as real processes: start-up refusals, SIGTERM, SIGKILL at bad moments |
| `test_store.py`, `test_config.py` | schema, transactions, file permissions, settings |

### Do the tests notice real faults?

`tools/fault_injection.py` plants one fault at a time in a temporary copy (skip the signature
check, announce a wrong amount, acknowledge before storing) and runs the tests that should catch
it. Results are in `tests/fault-injection-results.txt`. **They are from before the reviews' fixes.**
The faults in the tool match lines of the old code, so the tool has to be updated before it is run
again (see the resolution file of the correctness review).

## Environment variables

`.env.example` documents each one. Summary:

| Variable | Default | Meaning |
| --- | --- | --- |
| `SOUNDBOX_ENV` | `production` | `production`, `dev` or `test`. Only `production` insists on real secrets. |
| `SOUNDBOX_MASTER_KEY` | none | 64 hex characters. Encrypts every device key in the database. Required in production. Make one with `soundboxctl master-key`. |
| `SOUNDBOX_DB_PATH` | `data/soundbox.db` | The SQLite file. |
| `SOUNDBOX_HOST` | `127.0.0.1` | Listen address. |
| `SOUNDBOX_PORT` | `8000` | Listen port. |
| `SOUNDBOX_PUBLIC_URL` | `http://127.0.0.1:<port>` | Where the backend can be reached. The mock gateway posts its notifications here. |
| `SOUNDBOX_TRUSTED_PROXIES` | `0` | How many reverse proxies stand in front of the server (see "Behind a proxy"). |
| `SOUNDBOX_FORWARDED_ALLOW_IPS` | `127.0.0.1` | The other way: addresses of proxies whose `X-Forwarded-For` is trusted. `*` is refused in production. Set one of the two, not both. |
| `SOUNDBOX_GATEWAYS` | none in production, else `mock` | Adapters to load, comma-separated. |
| `SOUNDBOX_ALLOW_MOCK` | none | `1` allows the mock gateway in production, for a demo. |
| `SOUNDBOX_RETENTION_DAYS` | `400` | Age at which payer names and handled messages are deleted. At least 366. |
| `SOUNDBOX_MOCK_WEBHOOK_SECRET` | none | The mock gateway's signing secret. Required in production if `mock` is loaded. |
| `SOUNDBOX_MOCK_PAY_TOKEN` | none | Token for `POST /mock/pay`. In production the route does not exist unless this is set. |
| `SOUNDBOX_CASHFREE_ENV` | none | `sandbox` or `production`. Required if `cashfree` is loaded. It selects one of two fixed addresses. |
| `SOUNDBOX_CASHFREE_APP_ID` | none | Cashfree App ID. |
| `SOUNDBOX_CASHFREE_SECRET_KEY` | none | Cashfree secret key. It also verifies the notifications. |
| `SOUNDBOX_CASHFREE_CUSTOMER_PHONE` | `9999999999` in the sandbox | 10 digits, sent as the customer of every order. Required in production: use the shop's own number. |
| `SOUNDBOX_LOG_LEVEL` | `INFO` | Logs are JSON lines on stderr. |
| `SOUNDBOX_DEVSIM_KEY` | none | Simulator only: the device key, if `--key-file` is not used. |

Without `SOUNDBOX_MASTER_KEY` the server does not start in production mode. It prints why and
exits with 1. The master key is read from the environment only. It is never written to the
database, to a log or to any file by this code.

## Register a device with `soundboxctl`

`soundboxctl` works on the database file directly (`SOUNDBOX_DB_PATH`). It needs
`SOUNDBOX_MASTER_KEY` only for `device add` and `master-key rotate`. All times are Indian time.

```sh
soundboxctl master-key                      # print a new random master key
soundboxctl merchant add --name "Sharma General Store" --gateway cashfree --max 500000 --ttl 300
soundboxctl merchant list
soundboxctl device add --merchant 1 --key-out device.key
soundboxctl device add --merchant 1 --id 0123456789abcdef --key-file made-at-bench.key
soundboxctl device list
soundboxctl device disable <id>             # disconnected within seconds, and refused after that
soundboxctl device enable <id>
soundboxctl sale list [--device <id>] [--limit 200]
soundboxctl sale check <sale id>            # have the running server ask the gateway again
soundboxctl payment list [--kind mismatch]
soundboxctl backup <file>
soundboxctl master-key rotate --new-key-file new.key
soundboxctl firmware offer --version 1.2.0 --url https://... --sha256 <hex> --size <bytes>
soundboxctl firmware show
soundboxctl firmware clear
```

Rules it keeps:

- A device key is never given on a command line. It is created here, or read from a file.
- The key is shown or written once. Only an encrypted copy is stored (AES-256-GCM under the
  master key, with the device ID bound in). There is no command that prints a stored key.
- `--key-out` creates the file with mode 0600 and never overwrites one. `--show-key` prints the new
  key on the screen instead, where it stays in the terminal's history.
- `--gateway` has no default in production, and `mock` is refused there without `SOUNDBOX_ALLOW_MOCK=1`.
- Amounts are whole paise. `--min` is at least 100, `--max` at most 10000000 (₹1,00,000).
  `--ttl` is 90 to 3600 seconds, with Cashfree 120 to 3600.

The device then needs the same ID and key (written at the bench; see architecture 6.5).

## HTTP surface

| Route | Who calls it |
| --- | --- |
| `GET /device/v1` (WebSocket, subprotocol `upisb.v1`) | devices |
| `POST /gw/<adapter>/webhook` | the payment gateway |
| `POST /mock/pay` | the demo "customer"; only with the mock gateway and a token |
| `GET /healthz` | monitoring; 200 `{"status":"ok"}`, or 503 if the database cannot be read or the background work has not been done for 60 seconds |

There are no admin routes and no API docs routes. TLS is expected from a reverse proxy or the
hosting platform in front of this process; the server itself speaks plain HTTP.

## Running it for a real shop

### Where

**Real payment data has to be hosted in India; Singapore is for the sandbox only**
(`../docs/research/india-compliance.md`). That covers the backups too.

### Behind a proxy

Failed handshakes are counted per client address, so the server has to know that address.

- **Set `SOUNDBOX_TRUSTED_PROXIES`** to the number of proxies between the internet and this process,
  usually 1. The address is then taken from the right-hand end of `X-Forwarded-For`, the part that
  the proxy wrote. A number that is too high lets clients choose their own address.
- Or name the proxy's address in `SOUNDBOX_FORWARDED_ALLOW_IPS`, if it never changes.
- **With neither, everybody shares the proxy's address.** A correct proof is still never refused.
  But only 20 handshakes per address may wait at a time, so somebody who opens many can push honest
  devices out before they have sent theirs.
- The process must not be reachable except through the proxy.
- **The proxy should also limit** the time for a request's headers and body, and the connections per
  address. The server has limits of its own (15 seconds per request, 200 unfinished requests, 200
  waiting handshakes, 20 per address), but the proxy stops a flood earlier. What a given hosting
  platform does here has not been checked.

### The clock

The host must keep its clock right by NTP, and somebody must hear about it when it does not.

- More than 5 minutes slow, or more than an hour fast: every Cashfree notification is refused.
- From 10 seconds fast, Cashfree should refuse every QR: its limit is 180 seconds and we ask for 170.
  This was read in the rules, not tried.
- Message numbers come from the clock too. A clock that was years ahead leaves high numbers behind.
  They still grow after it is set right, so nothing is lost.

### Backup and restore

```sh
soundboxctl backup /safe/place/soundbox-2026-12-25.db
```

- It may run while the server runs. It checks the copy, and never overwrites a file.
- **Do not copy `soundbox.db` and its `-wal` file by hand** while the server runs. The copy can be
  damaged, and it shows on the day it is needed.
- Nothing makes backups by itself. Run it from the host's scheduler, and copy the file to another place.
- **Keep the master key somewhere else than the backups.** Without the key a backup's device keys
  cannot be used, by a thief or by you.

To restore:

1. Stop the server.
2. Move `soundbox.db`, `soundbox.db-wal` and `soundbox.db-shm` to another folder. An old `-wal` file
   next to a restored database would damage it.
3. Copy the backup to `soundbox.db`. Its owner must be the user that the server runs as.
4. Start the server with the master key that was in use when the backup was made.
5. Sales and payments made after the backup are missing. Compare with the gateway's own list.
   Devices registered after it have to be registered again, with `device add --id --key-file`.

Devices go on announcing after a restore: message numbers come from the clock, so they are always
above the last one a device has heard. If they are not, the log says `link.numbers_behind` and the
server continues above it.

### A new master key

```sh
soundboxctl master-key > new.key           # in a folder that only you can read
# stop the server
soundboxctl master-key rotate --new-key-file new.key
# put the new key into SOUNDBOX_MASTER_KEY, start the server, delete new.key
```

It changes all keys or none, also if it is killed half-way. Older backups still need the old key.
**It does not undo a leak.** Whoever has an old database together with the old master key has the
device keys themselves. A finished device's key is burnt into its chip and cannot be replaced: such
devices need a new board (architecture, section 9).

### One server

A second server on the same database refuses to start (`soundbox.db.lock`). A host that starts the
new version before it stops the old one has to be told to stop the old one first. The lock works on
one computer and not reliably on network storage.

### What is deleted

Once a day, for everything older than `SOUNDBOX_RETENTION_DAYS`:

- the masked payer is removed from payments, and from messages that a device never acknowledged;
- acknowledged messages and the record of handled notifications are deleted.

Sales and payment amounts stay: they are the shop's accounts. An old notification that is repeated
still cannot count twice, because the payment's own ID stays. **Backups are not touched**, so delete
old ones by the same rule.

### How often the gateway is asked

The signed notification is the main path. The status API is the second one, and it is limited: the
gateway answers **at most three times per sale**.

| The gateway's answer when the countdown ends | What happens |
| --- | --- |
| Paid | The payment is counted as if it had been notified. |
| Not paid | The sale closes as `expired`. Asked again 10 minutes and 1 hour after that. |
| Pending | Asked again after 30 seconds. If still pending, the sale closes as `unknown`. Asked a last time 10 minutes after that. |
| No answer | Asked again after 5 seconds. If still none, the sale closes as `unknown`. Then after 1, 2, 4 ... minutes, later every 6 hours, for about 3 days. Then the log says `sale.never_checked`, an error. |

- A call without an answer does not count as one of the three.
- After `sale.never_checked`, look at the sale in the gateway's dashboard, or run
  `soundboxctl sale check <id>`.
- `unknown` is "Not confirmed" on the device. It is never called "not paid".

## Container

```sh
podman build --format docker -t soundbox-backend .
podman run --rm -p 127.0.0.1:8000:8000 -v soundbox-data:/data \
  -e SOUNDBOX_MASTER_KEY -e SOUNDBOX_GATEWAYS=mock -e SOUNDBOX_ALLOW_MOCK=1 \
  -e SOUNDBOX_MOCK_WEBHOOK_SECRET \
  soundbox-backend
```

This is a demo with the mock gateway. For Cashfree, give its variables instead.

`-e NAME` without a value passes the variable from your shell, so the secret is not in the
command line or in the image. The image runs as a non-root user, keeps the database in `/data`
and holds no secret. `soundboxctl` is in the image:
`podman exec <container> soundboxctl device list`.

The image was built with podman and run once: it refuses to start without the master key, it
answers `/healthz`, and a simulated sale against it went through. That was before the reviews'
fixes; it has not been built since. It has not been deployed anywhere. The base images are named by
tag and not yet by digest.

## Layout

```
backend/
  pyproject.toml, uv.lock     the uv project
  .env.example                every setting, documented
  Containerfile
  src/soundbox/
    app.py                    puts the parts together (FastAPI)
    server.py                 `soundbox-server`: settings, uvicorn
    config.py                 settings from the environment
    crypto.py                 HMAC proofs and tags, session key, device-key wrapping
    transport.py              deadlines for HTTP requests and dead WebSockets (uvicorn has none)
    link/                     the device link: wire format, handshake, sessions, limits, addresses
    sales/                    the sale state machine: ledger (transactions), service
    gateways/                 base.py (the adapter interface), mock.py, cashfree.py, upi.py
    webhooks.py               POST /gw/<adapter>/webhook
    reconcile.py              expiry, status checks, closing QRs, deleting old data
    store/                    SQLite: connection, migrations, queries
    mockpay.py                POST /mock/pay
    cli.py                    `soundboxctl`
    devsim/                   the device simulator: link, device, speech, terminal
    log.py, clock.py, ids.py
  tests/
```

## Adding a gateway adapter

One new file and one line.

1. Write `src/soundbox/gateways/<name>.py` with a class that extends `GatewayAdapter`
   (`gateways/base.py`). Three methods are required: `create_qr`, `verify_webhook`,
   `fetch_status`. `close_qr` and `simulate_payment` are optional. `verify_webhook` gets the
   request headers and the raw body bytes and must check the signature on those bytes before it
   parses anything.
2. Add a `build(settings, clock)` function and register it in `FACTORIES` in
   `gateways/__init__.py`.
3. Name it in `SOUNDBOX_GATEWAYS` and set `gateway` on the merchant.

The adapter's secrets come from `SOUNDBOX_<NAME>_...` variables (`settings.gateway_env`).
Nothing outside `gateways/` needs to change. `tests/test_gateways.py` shows a second adapter
with a different signature scheme going through the same routes.

## What is and is not production-ready

Done and tested here:

- The device protocol, server side and device side, to the letter of `docs/protocol.md`,
  including the test vectors.
- Exactly-once handling of gateway notifications, with the database's unique keys as the
  last line of defence, and one `BEGIN IMMEDIATE` transaction per notification.
- Reliable delivery to devices: outbox, acknowledgement, re-send before `ready`.
- Durability across a killed process (`test_process.py`). SQLite runs in WAL mode with
  `synchronous=FULL`.
- Backup while running, restore, and a new master key. One slow gateway, stuck device or unfinished
  request does not hold up the others.
- Refusing to start without the master key. No secret, key, proof, tag, signature or full
  payer address in logs.

Not done, or not proven:

- **No proven gateway integration.** The Cashfree adapter has only met recordings of the sandbox.
  What a production QR holds, whether a new account gets the QR channel, and what happens when a
  customer pays just after an attempt ends at a real bank are unknown.
- **No real device.** Timing, memory and TLS behaviour of the ESP32 firmware are untested.
- **No TLS in this process.** Put it behind a TLS-terminating proxy (see "Behind a proxy").
- **One process, one SQLite file.** That is the design (architecture 5.1). There is no
  replication and no failover.
- **Rate limits are in memory.** They reset when the process restarts.
- **The mock gateway forgets its QRs when the process restarts.** The backend's own records
  survive; only the mock's "is this QR paid" memory is lost.
- **No scheduled backups, metrics or alerting.** Logs are the only output. `GET /healthz` is the
  only probe. Lines with level `ERROR` need a person.
- **No admin interface.** `soundboxctl` on the database file is all there is.
- **Firmware updates are only offered.** The server sends `ota.offer` and stores `ota.result`.
  It does not host images, sign them or stage rollouts.
- **No load testing.** Nothing here says how many devices one process carries.
- **The 60-second silence rule** (protocol section 7) is kept by the WebSocket server's own
  ping timer, not by counting application frames. A dead connection is closed within 60
  seconds. If its last data cannot be delivered either, the socket is cut off without a close code.

## Known limits of the current design

- If the process dies after the gateway created a QR but before its reference was stored, the
  sale is failed at the next start and the device shows an error. A payment for that QR would
  arrive as an unmatched ("orphan") payment and is stored and flagged, not announced as a sale.
- A payment stored as `orphan` stays one, even if a later status check names its sale. No way into
  this was found: the QR is shown only after its reference is stored.
- A payment of the wrong amount does not close the sale. The sale stays open until it is paid
  with the right amount, cancelled or expired. The device gets an alert.
- A second payment for a sale that is already paid is stored as `extra` and announced to the
  shopkeeper as a late payment, so that it is noticed and can be refunded.
