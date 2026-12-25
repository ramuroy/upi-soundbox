# Results, 25 December 2026

**State: stopped early, at a checkpoint.** The harness is complete and every target has run. The long
runs (20 minutes for each main target) have not been done: only `sale` ran for 12 minutes, all other
targets for 5 to 30 seconds. See "How to go on".

| | |
|---|---|
| Tested | Commit `40b2633` (`40b263369f36ed48211c1dcbec23abd309a3df29`), taken out with `git archive`. SHA-256 of all 102 files: `tested-files.sha256` |
| Compiler | gcc 16.2.1, AddressSanitizer and UndefinedBehaviorSanitizer; Python 3.13.17 for the server side |
| Machine | A PC under heavy load, one process at a time, `nice -n 10`, at most 900 MB for the fuzzer |
| Logs | `logs/`: date, exact command, seed, cases, edges, end. `SAN_LIBDIR` and folder names are left out |
| Failing inputs | `failing-inputs.txt`: name, target, input |

No AddressSanitizer or UndefinedBehaviorSanitizer report came from any component in any run.

## Runs

Seed 1, with the known findings passed over (`-k`). "Edges" are the branches of the components that
were reached; the number of all branches is not known, so this is no percentage. The corpus that was
kept is in `../corpus/`.

| Target | Cases | Seconds | Edges | Inputs in the corpus | Failures |
|---|---|---|---|---|---|
| `sale` (stopped by hand) | 127 808 | 721 | 1669 | not saved | 0 |
| `sale` | 4 544 | 30 | 1658 | 76 | 0 |
| `link` | 8 832 | 30 | 2023 | 168 | 0 |
| `keypad` | 4 000 | 30 | 158 | 13 | 0 |
| `msg` | 78 080 | 15 | 625 | 100 | 0 |
| `json` | 41 248 | 15 | 479 | 69 | 0 |
| `pack` | 389 920 | 15 | 235 | 33 | 0 |
| `update` | 146 496 | 10 | 174 | 44 | 0 |
| `menu` | 326 016 | 10 | 100 | 30 | 0 |
| `form` | 166 336 | 10 | 175 | 26 | 0 |
| `power` | 7 744 | 10 | 215 | 20 | 0 |
| `setup` | 24 416 | 10 | 120 | 20 | 0 |
| `amount` | 23 072 | 10 | 146 | 21 | 0 |
| `chord` | 225 504 | 5 | 23 | 5 | 0 |
| `wsmsg` | 53 056 | 10 | 52 | 9 | 0 |
| `voice` | 82 528 | 10 | 142 | 15 | 0 |
| `sound` | 864 | 10 | 98 | 18 | 0 |
| `screen` | 5 088 | 10 | 980 | 50 | 0 |
| `qr` | 768 | 10 | 505 | 6 | 0 |
| C against Python (`make diff`) | 194 223 | 60 | | | 40 differences, all explained |
| Running backend (`make server`) | 983 | 62 | | | 2 findings |

While the harness was being written there were also short rounds of 15 to 30 seconds for each target
with seeds 1 and 7. Their logs were not kept; the inputs that failed are in `failing-inputs.txt`.

After these runs one check was added to `fuzz_link.c` (see "Planted faults") and the harness learned to
build for a newer tree. With that last version (`harness.sha256`) all 18 targets passed once more on the
same commit, 5 s each (`logs/smoke-40b2633-final-harness.log`), and the 15 targets that fit passed on the
changed working tree (`logs/smoke-working-tree-0912.log`). Line numbers of `fuzz_*.c` in older logs can
be a few lines off.

## Faults found in the firmware

### 1. `sb_json_get_uint` returns numbers above its limit (`uint-max`)

`components/link/src/sb_json.c:681`. `if (val > (max - d) / 10u)`: if the limit is smaller than the
digit, `max - d` wraps around and the check passes. The header promises "no larger than max". With
limit 0 the text `9999999999999999` gives that number.

- Reach: none today. Every caller passes a large limit.
- Replay: `build/fuzz -t json -v -x 7b22223a22222c226d7367223a37`. Found in case 3, 0.03 s.
- Proposed fix: `if (d > max || val > (max - d) / 10u)`.

### 2. A stronger USB source is granted after up to twice the time (`slow-upgrade`)

`components/power/src/sb_power.c:346`, in `sb_power_sample()`: "Losing a level loses every level
above it". After a short break the filter of the higher class can be ready one sample before the filter
of the lower one. It is then put back to zero and has to wait the whole `upgrade_ms` again.
`sb_power.h` says: counted from the first sample that showed it.

- Effect: small, and on the safe side. The device stays on the weaker class for longer.
- Replay: `build/fuzz -t power -v -x 00000900005000c8fcc3c300000000b7d1003800d93c00390000`. Case 80,
  0.1 s.
- Proposed fix: reset the higher filters only when the lower class was granted and is lost, not when
  it has not been granted yet.

### 3. The set-up screen stays although everything works (`setup-stays`)

`components/setup/src/sb_setup.c`, `sb_setup_on_phone()` (line 69) and `sb_setup_on_server()` (109).
First set-up: the network is stored, the server does not answer for 60 s, the phone leaves the access
point. The step goes back to JOIN_AP and the reason is forgotten. When the server answers later,
`sb_setup_on_server()` does nothing in that step. Cancel does not work either, because set-up was not
opened from the menu. The shop can not sell until somebody restarts the device.

- Replay: `build/fuzz -t setup -v -x a94368ce`. Case 89, 0.03 s.
- Proposed fix: remember that a network was stored; then an answer of the server ends the set-up in
  every step.

### 4. A stored network is left for good (`setup-left`)

`sb_setup_on_join_failed()` (line 99) with `JOIN_TRIES` in `main/app.c`. While the server is being
checked, a second failure to join makes the device leave the network it has just stored, and it does not
come back until the form is sent again or the device restarts. architecture.md, 6.5: "The network is
stored as soon as the device has an address on it, even if the backend does not answer: the shop's
internet may be down that day".

- Replay: `build/fuzz -t setup -v -x ff3a068c4e`. Case 111, 0.02 s.
- Proposed fix: once a network is stored, keep trying it.

**Later work:** the working tree of the same day has a new `sb_setup` that remembers the stored
network. There the `setup` target runs without findings 3 and 4 (10 s, 14 624 cases, nothing passed
over). Findings 1 and 2 are still there.

### Four faults that a review had found before

The checks find all four on their own. Each was searched for with the others passed over, seed 1:

| Name | Found by | Case | Time | What the check says |
|---|---|---|---|---|
| `first-digit` | `link` | 462 | 1.1 s | 57 rupees typed, 700 paise asked for |
| `sound-cut` | `sale` | 97 | 0.2 s | message 1 was never announced to its end (G3) |
| `repeat-in-sale` | `sale` | 1 087 | 4.7 s | "Payment received" while the sale on the screen is not paid (5.3) |
| `low-number` | `link` | 5 556 | 20.5 s | payment 7 is acknowledged, but it was never announced (G3) |

`low-number` can not be found by `sale` (32 576 cases, 200 s): a server that follows the protocol never
goes back with its numbers.

## Faults found in the backend

### 5. Half a surrogate pair ends the connection with "internal error"

A device message with a string like `"\ud800"` is accepted by `is_text()` in
`backend/src/soundbox/link/wire.py:85`. The database then raises `UnicodeEncodeError`, and the
connection is closed with 1011 and a stack trace in the log. protocol.md, section 4, rule 3: a message
that fails the field rules is closed with 4400.

- Message: `{"t":"sale.cancel","sale":"\ud800"}`. Only a device with a good key can send it, so the
  effect is small. By reading: `version` and `detail` of `ota.result` and `fw` of `hello` go the same
  way.
- The same text in `upi` makes `check_server_message()` raise `UnicodeEncodeError` (`wire.py:249`),
  which concerns the device simulator.
- Proposed fix: `is_text()` refuses strings that can not be written as UTF-8.

### 6. One alert with a very large amount blocks a device

A signed notification with a wrong amount above 99 999 999 999 paise becomes an `alert` with that
amount. The C code refuses amounts above that limit and closes with 4400. The message is reliable, so
it comes first on every new connection, before `ready`: the device never gets ready again until the
message is taken out of the database. In the run the server's message was refused 74 times.

- Message: `{"t":"alert","msg":13,"code":"mismatch","amount":100000000000}`.
- Reach: only through the mock gateway. The Cashfree adapter refuses more than 10 000 000 rupees
  (`gateways/cashfree.py:109`). A new adapter would need the same limit.
- Proposed fix: one limit for amounts in `PaymentEvent`, for all adapters, and the limit in
  protocol.md, 5.2.

### 7. The operator can offer an update that no device can read

`firmware_offer` in `backend/src/soundbox/cli.py:195` checks only that the address starts with
`https://` and that the size is above 0. The device takes an address of at most 512 bytes with a host,
and a size below 2^32. With a longer address (signed download links often are) every device closes with
4400 after every `ready` and connects again, for as long as the offer stands. Shown by the comparison
below ("url longer than 512"), not by a run with a device.

- Proposed fix: the same limits in the command and in `check_server_message()`, and in protocol.md,
  5.2, which gives none today.

By reading, all three are still in the working tree of the same day (only `fw` in `hello` is now limited
to printable ASCII).

## C against Python

`make diff`, seed 1, 60 s: 116 937 payloads, 29 113 frames, 22 989 handshake texts, 25 184 messages of
the device. For whole frames (any number up to 2^64 - 2, wrong direction, changed tag, sizes around the
limits) both sides always gave the same close code. Everything the C code sent was accepted by the Python
code with the same values. The 40 differences are these rules. "Right" is what protocol.md says; where it
says nothing, the document should decide.

| # | Message | C | Python | What the protocol says | Right |
|---|---|---|---|---|---|
| 1 | `amount`, `cfg.min`, `cfg.max` from 1 to 99, or 10 000 001 to 99 999 999 999 | takes it | 4400 | 5.1: "`amount`: integer, 100 to 10 000 000" for `sale.create`. 5.2 gives no limits. | Open. The money can not be wrong: 5.3 makes the device compare with what it asked for |
| 2 | `msg` is 0 | takes it | 4400 | 6: "Numbers go up by 1 per device". The first number is not given. | Open; Python's reading (from 1) is the usual one |
| 3 | `upi` without `upi://` | 4400 | takes it | 5.2: "the gateway's `upi://` string" | C. The backend checks it before it sends |
| 4 | `ready` without the field `sale` | 4400 | takes it | 5.2: "`sale`: `null`, or the device's open sale" | C |
| 5 | The same name twice in one object, also in unknown fields and types | 4400 | takes the last one | Nothing. 4, rule 3: "a JSON object" | Open. Refusing is safer |
| 6 | Half a surrogate pair (`"\ud800"`) | 4400 | takes it, or raises an error (fault 5) | Nothing | C: it is not a character, and can not be sent on |
| 7 | `\u0000` in a string that is used | 4400 | takes it | Nothing | Open |
| 8 | Nesting deeper than 8, also in unknown fields | 4400 | takes it | 10: "Receivers ignore unknown types and unknown fields" | Python by the text. The limit should be written down |
| 9 | Whole numbers: above 2^53 - 1 (`time`, `msg`), above 2^32 - 1 (`ttl`, `age`, `size`), `-0`, a negative `time` | 4400 | takes it | Nothing about size. 5: "JSON integers", "whole seconds" | Open. The limits should be written down |
| 10 | `alert.amount` below 0 or above 99 999 999 999 | 4400 | takes it | Nothing | Open; see fault 6 |
| 11 | `ota.offer`: `version` empty or over 32 characters, `url` over 512 bytes or without a host | 4400 | takes it | 3: `fw` "at most 32 characters". 5.2: "`url` (https)" | Open; see fault 7 |
| 12 | Handshake text over 512 bytes, but not over 512 characters | 4400 | takes it | Nothing | Open. Python should count bytes |
| 13 | `welcome` with a proof that is not 64 hex digits | 4401 | 4400 | 3: "If it is wrong, close the connection, show "Server not verified"" | Both close. No code is given |

By reading, not by a run: if the server does not select the subprotocol, the C code closes with 1002 and the
simulator with 4400; after a wrong server proof, C closes with 4401 and the simulator with 1000.

One more difference was found by hand (`diff_wire.py --payload`), because the run changes too few fields at
once to reach it: `cfg.min` above `cfg.max` is refused by C and taken by Python. protocol.md does not
mention it; the backend's command line checks it.

The backend can not send any of these today, except number 10 (fault 6) and number 11 (fault 7).

## Planted faults

`make plant`, seed 1, at most 60 s for each, on a copy of the same commit. The input that found a fault
passes in the program without it. All five kinds that had to be shown are found:

| Fault | Target | Case | Time | Found by |
|---|---|---|---|---|
| Off by one: a string may fill its buffer, the NUL goes behind it | `json` | 27 | 0.1 s | AddressSanitizer, `sb_json.c:646` |
| Length check missing: a frame shorter than its tag | `link` | 188 | 1.0 s | AddressSanitizer |
| Tag check skipped | `link` | 23 | 0.1 s | "a message out of nowhere" |
| Wrong transition: a QR with no seconds left goes to Paid | `sale` | 890 | 2.9 s | "the screen went from "Enter amount" to "Paid" for no good reason" |
| Signed overflow: paise counted in an `int` | `amount` | 2 | 0.1 s | UndefinedBehaviorSanitizer, `sb_amount.c:23` |

Fourteen more:

| Fault | Target | Case | Time |
|---|---|---|---|
| Only 31 of the 32 tag bytes are compared | `link` | 8 284 | 27.5 s |
| Frames from the server are not counted (replay) | `link` | 1 | 0.0 s |
| The session key stays in memory after the link is down | `link` | 1 | 0.0 s |
| A message with the stored number is announced again | `sale` | 2 | 0.0 s |
| Acknowledged although the number could not be stored | `sale` | 258 | 0.6 s |
| Paid for another sale is taken for the sale on the screen | `link` | 2 414 | 5.3 s |
| The QR of a wrong amount is shown | `link` | 122 | 0.3 s |
| Voice pack larger than its partition | `pack` | 73 | 0.1 s |
| WebSocket message: one byte too many fits into the buffer | `wsmsg` | 20 | 0.0 s |
| Keypad: phantom keys are not blocked | `keypad` | 2 | 0.0 s |
| Update larger than its slot | `update` | 46 | 0.0 s |
| QR strip one row below the screen | `qr` | 1 | 0.0 s |
| **Not found:** voice pack, the length of a clip is not checked against the data | `pack` | | 60 s, 3 910 720 cases |
| **Not found:** a line of text may run over the right edge | `screen` | | 60 s, 41 536 cases |

- In the first round 15 of 19 were found (`logs/plant-seed1.log`). "Paid for another sale" and "the QR of
  a wrong amount" were searched with `sale`, whose server never sends such a thing; with `link` the first
  one was found at once. The second one was not, in 120 s: no check compared the amount of the QR with the
  amount on the screen. The check was added to `fuzz_link.c`, and finds it in 0.3 s.
- The voice pack fault is a gap in the harness: it takes clip lengths that add up to more than 2^32
  and still end at the right place. A seed with such an index is needed.
- The screen fault can not show: lines are cut to the width of the screen before they are drawn, and
  that is checked. The changed line is a second safety net.

## Harness mistakes

Found and corrected while it was written; the inputs are at the end of `failing-inputs.txt`: a bounce of
a key was counted for the wrong touch, a power cut excused only the last announcement, the end of the
set-up was timed from the wrong moment, one of two right error codes of `sb_voice_announce` was refused.

## How to go on

See `../README.md`, "How to go on".
