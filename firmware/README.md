# upi-soundbox firmware

The device side of the project: ESP32-S3, C, ESP-IDF v6.1.1 (decision UP-024). The design is in
`../docs/architecture.md` section 6, the wire format in `../docs/protocol.md`.

## Status

Read this first.

- **Here now: the logic, tested on a PC.** Amount entry, keypad debounce, the device link, the
  sale state machine, the announcement word lists, the voice-pack reader, the QR layout and the
  USB-C source classes. None of it includes an ESP-IDF header.
- **Not here yet: the application.** No Wi-Fi, TLS, display, I2S, ADC, flash storage, update or
  set-up code, and no ESP-IDF project file. Nothing in this folder can be flashed to a board.
- **Nothing has run on an ESP32 or on the real board.** The board is not built.
- **There is no final voice.** The tool can make a placeholder pack with a machine voice for
  development. Nobody has yet listened to and approved a voice.

## Components

| Component | Header | What it does |
| --- | --- | --- |
| `common` | `sb_types.h`, `sb_key.h` | Shared types: amounts in paise, time in ms, logical keys |
| `amount` | `sb_amount.h` | Amount entry and limits, Indian digit grouping |
| `keypad` | `sb_keypad.h` | 4x4 matrix scan: debounce, ghost keys, stuck keys, auto-repeat |
| `link` | `sb_link.h`, `sb_json.h` | Handshake, authenticated frames, reliable messages, back-off; strict JSON |
| `sale` | `sb_sale.h` | The sale state machine and what the screen and speaker are told |
| `voice` | `sb_voice.h`, `sb_voicepack.h` | Amount to clip list in English and Hindi; voice-pack reader |
| `qrlayout` | `sb_qr.h` | QR encoding, module size, position, strip-by-strip drawing |
| `qrcodegen` | `qrcodegen.h` | Project Nayuki's QR encoder, vendored unmodified (MIT) |
| `power` | `sb_power.h` | USB-C current class from the CC pins, and the limits that follow |

Rules every component keeps: no memory allocation, no ESP-IDF or FreeRTOS headers, public names
start with `sb_`. `tools/lint_sources.py` checks them.

## Run the tests

Needs `make`, `gcc` and `python3`; `uv` for the Python tests.

```sh
cd host_tests
make test
```

This runs every C test twice: once with the address and undefined-behaviour sanitizers, once
optimised without them. Then it runs the Python tests, which decode the drawn QR with an
independent reader and check the voice-pack tool against the C reader.

The sanitizer build needs gcc's runtime libraries (Fedora: `sudo dnf install libasan libubsan`).
Without them use `make test-plain py`. `make fuzz` runs the fuzz tests for longer.

`python3 py/fault_injection.py` breaks the code on purpose in a temporary copy, one fault at a
time, and checks that a test fails. Results: `host_tests/fault-injection-results.txt`, 86 of 87
caught, and the last one cannot happen (the file says why).

## What the ESP-IDF application must supply

| For | It must |
| --- | --- |
| `sb_link` | Open and close the WebSocket, send text and binary frames and pings, compute HMAC-SHA256 with the eFuse key and with the session key, give random bytes, store the last message number in flash, pass every event back with its connection number |
| `sb_sale` | Draw the described screen, play the announcement, pass on keys and link messages |
| `sb_keypad` | Drive rows open-drain, read columns, call the scan every 1 ms |
| `sb_voicepack` | Map the partition into memory and supply SHA-256 |
| `sb_power` | Read both CC pins and pass the voltage **at the CC pin** in millivolts |

The link, sale and keypad code has no locking. Call each from one task, and call `sb_link_tick`
and `sb_sale_tick` at least every 250 ms.

## Things to know

- **Only `upi://` strings are drawn.** `sb_link` closes the connection if the server sends
  anything else as a QR payload, so a faulty or hostile server cannot make the counter show a web
  link. Cashfree's sandbox QR holds an `https://` simulator link, so that sandbox cannot be shown
  on the device as it stands (`../docs/research/gateway-sandboxes.md`).
- **QR size.** Up to 152 bytes the modules are 4 pixels wide. From 153 to 425 bytes they are 3
  pixels, which is harder to scan. Longer strings are refused.
- **CC sensing is being changed on the board.** The hardware review puts a divider between each
  CC pin and the ADC. The application must undo the divider before calling `sb_power`.

## Voice packs

`tools/voicepack.py` builds, checks and unpacks voice packs. The clip list is
`components/voice/data/clips.tsv`; `gen-c` makes the C table from it.

```sh
python3 tools/voicepack.py list
python3 tools/voicepack.py placeholder dev.sbvp   # machine voice, development only
python3 tools/voicepack.py verify dev.sbvp
```
