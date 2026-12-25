# Fuzz tests

Random and changed input for the parts of the firmware that take bytes from the network, from flash
or from a user, and the same bytes for the Python side of the protocol. Results of the runs so far, with
every fault and its replay input: [`results/README.md`](results/README.md).

**State, 25 December 2026:** all 18 targets run on commit `40b2633`. Four faults were found in the
firmware and three in the backend. The long runs are still to do, and three targets must be moved to
newer interfaces: see "How to go on".

The fuzzer is a small program of its own (`fuzz.c`). It needs only gcc. AddressSanitizer and
UndefinedBehaviorSanitizer are on, and stop the program at the first report.

## Use

```
cd firmware/host_tests/fuzz
make                                     # the fuzzer, and the library for the comparison
make list                                # the targets
make smoke                               # every target for 5 seconds
make run TARGET=link SEED=2 SECONDS=1200
make diff SECONDS=1200                   # the same frames into the C and the Python code
make server SECONDS=600                  # changed messages into the running backend
make plant                               # planted faults: are they found?
```

| Variable | Meaning |
|---|---|
| `TREE` | The `firmware` folder to test. Default: this one. Another one can be a copy of a commit: `git archive COMMIT firmware backend docs \| tar -x -C FOLDER`, then `TREE=FOLDER/firmware`. |
| `SAN_LIBDIR` | Where `libasan` and `libubsan` are, if gcc does not find them (as in `../Makefile`) |
| `BUILD` | The build folder. Default: `build`, which git ignores. Use another one for another `TREE`. |
| `KNOWN` | Findings to pass over. Default: the ones listed below. `KNOWN=` (empty) reports them too. |
| `PY` | The Python of the backend's virtual environment |

A failure prints what was wrong, the seed, the number of the case and the input in hexadecimal, and
writes the input to `build/found/`. The same seed, program and corpus give the same cases again. The
input alone is enough to replay it:

```
build/fuzz -t link -x 0a1b2c...          # replay
build/fuzz -t link -v -x 0a1b2c...       # and tell every step
build/fuzz -t link -m -x 0a1b2c...       # make it smaller first
```

## How it works

- An input is a string of bytes. Each target reads its events out of it: "connect", "the server sends
  a changed frame", "a key goes down", "the power fails". So any string of bytes is a valid run, and
  one that failed can be made shorter by leaving bytes out.
- New inputs come from old ones: bit flips, bytes cut out, doubled, swapped or overwritten, numbers
  at the edges, parts of two inputs joined. JSON text is also changed by its parts: a field left out,
  doubled, renamed or given another value, deep nesting, numbers like `-0` and `1e2`, bad UTF-8.
- The components are built with a counter in every branch (`-fsanitize-coverage=trace-pc`). An input
  that reaches a new branch is kept and changed further. The smallest set of inputs that reaches all
  of them is in `corpus/`, one line of hexadecimal each, and is the start of the next run.
- Every buffer that a component gets is allocated with its exact size, so that one byte too many is
  seen.
- The programs that decide what is right (`fuzz_*.c`) hold a model of their own: what the server sent
  with a good tag, what the customer paid, what was stored. They never ask the component.

## Targets

| Target | Code under test | Checked after every step |
|---|---|---|
| `json` | `sb_json` | Every string that comes out is good UTF-8, fits its buffer and has its NUL; numbers inside their limit; what the writer wrote is read back the same. Whether a text should be accepted at all is checked by `diff_wire.py`. |
| `msg` | `sb_link_parse_server_message` | The field rules of protocol.md, section 5, for everything that is accepted; the same answer a second time |
| `form` | `sb_setup_parse_form`, `sb_setup_page` | Only the right token; a form comes back as it was typed; the name of a network can not put markup into the page |
| `pack` | `sb_voicepack`, player | Also packs with a right hash and wrong contents: every clip lies inside the pack and is found; the clips cover the data; a refused pack gives no clip |
| `update` | `sb_update` | Starts only when it may (asked for, or the quiet hour), three tries an hour apart, a roll-back is noticed, a refused version is not offered again, a new version still works |
| `menu` | `sb_menu` | Any stored bytes; every key; the menu always closes by itself |
| `link` | `sb_link` with `sb_sale` behind it | A network that changes, drops, repeats and invents frames: nothing without a good tag is delivered; the close code; the session key is gone after the link is down; `ack` only after the number is stored |
| `sale` | `sb_link`, `sb_sale`, `sb_voice` | A server that follows the protocol, a customer, a shopkeeper, bad luck (power cut, full store, lost link): see below |
| `keypad` | `sb_keypad` | A matrix without diodes, contacts that bounce, late scans: one touch is one press, no phantom key, no key that stays down, an overflow is reported |
| `amount` | `sb_amount` | A second model keeps the text as typed: same text, same paise, same answer for every key |
| `power` | `sb_power` | A class only after the pins have shown it for the set time; a lower class in time; every change is reported |
| `chord` | `sb_chord` | A factory reset only if both keys were held from power-up for the whole time |
| `wsmsg` | `sb_wsmsg` | A message from frames and pieces of any size; a broken one is refused and leaves nothing behind |
| `setup` | `sb_setup` | Never stuck: with a stored network and a server that answers, the device sells again |
| `voice` | `sb_voice` | The clips are read back as words: they say the amount |
| `sound` | `sb_sound` | Blocks of any size; samples inside their range; the right length; it ends |
| `screen` | `sb_ui`, `sb_font` | Any text; strips of any height look like the whole screen; no line without a picture for every character |
| `qr` | `sb_qr`, `qrcodegen` | The panel shows the code of `qrcodegen` pixel by pixel, with its quiet zone; size and layout |

What `link` and `sale` check about money (docs/protocol.md, docs/architecture.md):

- "Paid" on the screen or in sound only while a `sale.paid` with a good tag is delivered, with its
  amount, and never if the device asked for another amount. Not from a timer or a lost link.
- The stored message number never goes down, and a number that is stored is never announced again.
- `ack` is sent only for a number that is stored; every message of the server is announced in the end.
- "Not paid" only when the server has said so.
- At the end of every case the network and the server work again. The server's book and the device
  must agree, and a new sale of 12 rupees must work from the amount to the sound.

## The Python side

`diff_wire.py` gives the same bytes to the C code (as a library, `wire_lib.c`) and to
`backend/src/soundbox/link/wire.py`: message payloads, whole frames with any frame number, the
handshake texts, and what the device sends. It also holds a third, strict reading of the rules, which
gives every difference a name. A difference that has no name makes it fail.

`fuzz_server.py` runs the real backend in the same process on 127.0.0.1 and sends changed handshakes,
device messages and gateway notifications. No connection may end with "internal error", and every frame
the server sends goes through the C code of the device. Until faults 5 and 6 of `results/README.md` are
fixed, `make server` reports them and ends with an error.

## Known findings

These are reported once and passed over by default, so that the fuzzer can look behind them. When one
is fixed, take its name out of `KNOWN` in the Makefile. The details and the replay inputs are in
`results/README.md`.

| Name | Target | What |
|---|---|---|
| `uint-max` | `json` | A number above the limit is returned if the limit is below 9 |
| `slow-upgrade` | `power` | A higher power class can take twice the set time |
| `setup-stays` | `setup` | The set-up screen stays although the server answers |
| `setup-left` | `setup` | A stored network is left for good after two failures |
| `repeat-in-sale` | `sale` | The Repeat key announces a payment while another sale is open |
| `first-digit` | `link`, `sale` | The first digit after "Paid" is lost |
| `sound-cut` | `sale` | The number is stored before the sound has ended |
| `low-number` | `link` | A number below the stored one is acknowledged without a word |

## How to go on

1. **Test the commit that all targets fit.** From the top of the repository, with FOLDER as a full
   path (`make diff` and `make server` also need `PY=`, the backend's Python, because the copy has no
   virtual environment):

   ```
   git archive 40b2633 firmware backend docs | tar -x -C FOLDER
   make -C firmware/host_tests/fuzz TREE=FOLDER/firmware BUILD=FOLDER/build
   make -C firmware/host_tests/fuzz run TARGET=link TREE=FOLDER/firmware BUILD=FOLDER/build
   ```

2. **Move three targets to the new interfaces.** Later on the same day the firmware changed: a payment
   is now acknowledged after its sound has ended (`sb_link_handled`, the component `announce`), and an
   update keeps its state in one structure (`sb_update_state_t`). For such a tree the Makefile leaves out
   `link` and `sale` (`fuzz_link.c`) and `update` (`fuzz_flash.c`), and says so. The other 15 targets
   build and run there. To do:
   - `fuzz_link.c`: the callback `handled`, `sb_sale_heard` and `sb_sale_unheard`; the model must wait
     for the end of the sound before it expects the `ack`; `ready.closed`, `cfg.test`, `last` in `hello`
     and the reason `unknown`; Repeat has its own words now.
   - `fuzz_flash.c`: `sb_update_init` with the new structure, the count of failed trials, a cancelled
     download.
   - `messages.c`, `wire_lib.c` and `diff_wire.py`: the new fields of `ready`, `hello` and
     `sale.closed`, and `msg` from 1.
   - Then take the lines that leave targets out of the Makefile, and the fixed names out of `KNOWN`.
3. **New targets** for the new components `announce`, `clock` and `lockdown`.
4. **The long runs:** 20 minutes each for `link`, `sale`, `keypad`, `msg`, `json`, `pack` and
   `make diff`, 10 minutes for `make server`, 5 minutes for the others. More than one seed.
5. Put the log of every run into `results/logs/`, also of the ones that failed. Never overwrite one.

## Not covered

- `main/app.c` and `platform/`: they need ESP-IDF. The targets do what `app.c` does with the
  components, but they do not run it.
- Timing on the chip, two tasks at the same time, the Wi-Fi and TLS libraries, the display and audio
  drivers.
- The HMAC peripheral: the tests use the software SHA-256 of `../support`.
- The gateway adapters other than the mock one.
- The components `announce`, `clock` and `lockdown`, which are newer than this harness.
