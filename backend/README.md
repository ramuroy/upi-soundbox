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
  Passing tests are not a security review. Nobody other than the author has reviewed this code.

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

The second command prints the device ID and writes the device key to `device.key` (mode 0600,
ignored by git). Start the server:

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
3. The simulator prints `[screen] PAID: Paid ₹125.50` and
   `[speaker] Received one hundred twenty five rupees and fifty paise`.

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
- **In production a QR that is not `upi://`, or is for another amount, fails the sale.**
- **The countdown is at most 140 seconds,** whatever the shop's `--ttl` says. Cashfree lets a
  payment attempt live 3 minutes at most. We ask for 170 seconds, to allow for clock differences,
  and stop the countdown 30 seconds before that, because the one attempt watched to its end stopped
  26 seconds early. A shop with `--ttl 90` gets 60 seconds.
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
and kill it. They make no network calls except to `127.0.0.1`. The full run takes about two
minutes.

| File | What it checks |
| --- | --- |
| `test_vectors.py` | `docs/protocol-vectors.json`, byte for byte |
| `test_crypto.py`, `test_wire.py` | proofs, tags, key wrapping, message field rules |
| `test_handshake.py` | wrong proof, unknown and disabled devices (same answer, same delay), malformed hello, timeout, rate limits, second connection replaces the first |
| `test_frames.py` | tampered, replayed, dropped, reordered, reflected, text and oversize frames |
| `test_sales.py` | idempotent create, one open sale per device, limits, expiry, cancel, cancel racing a payment |
| `test_webhooks.py` | signatures on raw bytes, stale timestamps, duplicates, concurrent copies, mismatch, late and orphan payments |
| `test_reliable.py` | paid while offline, re-send until acknowledged, crash between commit and send |
| `test_reconcile.py` | status check before expiry, later checks, closing QRs |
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
it. Results are in `tests/fault-injection-results.txt`. One of the 58 faults is not caught:
"paid QR closed at gateway". It cannot happen today, because marking a sale paid also clears its
booked close in the same transaction. The check it removes is a second line of defence.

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
| `SOUNDBOX_FORWARDED_ALLOW_IPS` | `127.0.0.1` | Reverse proxies whose `X-Forwarded-For` is trusted. |
| `SOUNDBOX_GATEWAYS` | `mock` | Adapters to load, comma-separated. |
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
`SOUNDBOX_MASTER_KEY` only for `device add`.

```sh
soundboxctl master-key                      # print a new random master key
soundboxctl merchant add --name "Sharma General Store" --max 500000 --ttl 300
soundboxctl merchant list
soundboxctl device add --merchant 1         # prints the device ID, then the key, once
soundboxctl device add --merchant 1 --key-out device.key
soundboxctl device add --merchant 1 --id 0123456789abcdef --key-file made-at-bench.key
soundboxctl device list
soundboxctl device disable <id>             # its next handshake is refused
soundboxctl device enable <id>
soundboxctl sale list [--device <id>]
soundboxctl payment list [--kind mismatch]
soundboxctl firmware offer --version 1.2.0 --url https://... --sha256 <hex> --size <bytes>
soundboxctl firmware show
soundboxctl firmware clear
```

Rules it keeps:

- A device key is never given on a command line. It is created here, or read from a file.
- The key is shown or written once. Only an encrypted copy is stored (AES-256-GCM under the
  master key, with the device ID bound in). There is no command that prints a stored key.
- `--key-out` creates the file with mode 0600 and never overwrites one.
- Amounts are whole paise. `--min` is at least 100, `--max` at most 10000000 (₹1,00,000).
  `--ttl` is 90 to 3600 seconds.

The device then needs the same ID and key (written at the bench; see architecture 6.5).

## HTTP surface

| Route | Who calls it |
| --- | --- |
| `GET /device/v1` (WebSocket, subprotocol `upisb.v1`) | devices |
| `POST /gw/<adapter>/webhook` | the payment gateway |
| `POST /mock/pay` | the demo "customer"; only with the mock gateway and a token |
| `GET /healthz` | monitoring; `{"status":"ok"}` after one database read |

There are no admin routes and no API docs routes. TLS is expected from a reverse proxy or the
hosting platform in front of this process; the server itself speaks plain HTTP.

## Container

```sh
podman build --format docker -t soundbox-backend .
podman run --rm -p 127.0.0.1:8000:8000 -v soundbox-data:/data \
  -e SOUNDBOX_MASTER_KEY -e SOUNDBOX_MOCK_WEBHOOK_SECRET \
  soundbox-backend
```

`-e NAME` without a value passes the variable from your shell, so the secret is not in the
command line or in the image. The image runs as a non-root user, keeps the database in `/data`
and holds no secret. `soundboxctl` is in the image:
`podman exec <container> soundboxctl device list`.

The image was built with podman and run once: it refuses to start without the master key, it
answers `/healthz`, and a simulated sale against it went through. It has not been deployed
anywhere.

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
    link/                     the device link: wire format, handshake, sessions, rate limiter
    sales/                    the sale state machine: ledger (transactions), service
    gateways/                 base.py (the adapter interface), mock.py, cashfree.py, upi.py
    webhooks.py               POST /gw/<adapter>/webhook
    reconcile.py              expiry, status checks, closing QRs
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
- Refusing to start without the master key. No secret, key, proof, tag, signature or full
  payer address in logs.

Not done, or not proven:

- **No proven gateway integration.** The Cashfree adapter has only met recordings of the sandbox.
  What a production QR holds, whether a new account gets the QR channel, and what happens when a
  customer pays just after an attempt ends at a real bank are unknown.
- **No real device.** Timing, memory and TLS behaviour of the ESP32 firmware are untested.
- **No TLS in this process.** Put it behind a TLS-terminating proxy, and set
  `SOUNDBOX_FORWARDED_ALLOW_IPS` to that proxy, or the per-address handshake limit sees one
  address for everybody.
- **One process, one SQLite file.** That is the design (architecture 5.1). There is no
  replication and no failover. Back up the database file together with its `-wal` file.
- **Rate limits are in memory.** They reset when the process restarts.
- **The mock gateway forgets its QRs when the process restarts.** The backend's own records
  survive; only the mock's "is this QR paid" memory is lost.
- **No backups, metrics or alerting.** Logs are the only output. `GET /healthz` is the only probe.
- **No admin interface.** `soundboxctl` on the database file is all there is.
- **Firmware updates are only offered.** The server sends `ota.offer` and stores `ota.result`.
  It does not host images, sign them or stage rollouts.
- **Master key rotation is not implemented.** Changing `SOUNDBOX_MASTER_KEY` makes every
  stored device key unreadable.
- **No load testing.** Nothing here says how many devices one process carries.
- **The 60-second silence rule** (protocol section 7) is kept by the WebSocket server's own
  ping timer, not by counting application frames. A dead connection is closed within 60
  seconds, with close code 1011.

## Known limits of the current design

- If the process dies after the gateway created a QR but before its reference was stored, the
  sale is failed at the next start and the device shows an error. A payment for that QR would
  arrive as an unmatched ("orphan") payment and is stored and flagged, not announced as a sale.
- A payment of the wrong amount does not close the sale. The sale stays open until it is paid
  with the right amount, cancelled or expired. The device gets an alert.
- A second payment for a sale that is already paid is stored as `extra` and announced to the
  shopkeeper as a late payment, so that it is noticed and can be refunded.
