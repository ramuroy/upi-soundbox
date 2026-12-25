# Project status

*Last updated: 25 December 2026*

**Where things stand.** Everything that can be done on paper and on a PC has a first complete version: the server, the
firmware, the circuit board and the case. Nothing has been built, ordered or printed, and no real payment has been taken.

| Part | State |
|---|---|
| Backend | Written and tested (885 tests). The findings of two independent reviews are fixed, apart from a short list. It has never talked to a live gateway |
| Firmware | Written. It runs in an emulator against the real backend. The findings of two reviews are fixed, with a menu PIN left to the owner. No real ESP32 has run it |
| Circuit board | Schematic reviewed twice. Board fully routed, files for the board maker written. **No second person has reviewed the board layout** |
| Case | Designed. One fault is open: a USB plug with an angled body does not go in fully. Nothing printed |
| Payment gateway | Mock gateway only. Cashfree's sandbox adapter is written but has not called Cashfree yet |
| Voice | Machine voice as a placeholder. Nobody has listened to the candidates |

**The work is on the branch `build-out`.** `main` is older. To go on from another computer, see [How to resume](#how-to-resume).

Read alongside this:
- [`decisions.md`](decisions.md): every decision with its reasons, and a status table.
- [`research/payment-gateways.md`](research/payment-gateways.md): gateway comparison, NPCI and RBI
  rules, the test-mode finding (section 10), Razorpay pricing.
- [`research/hardware-components.md`](research/hardware-components.md): the October part choices.
  Where a paper review disagrees with it, the review is right.
- [`architecture.md`](architecture.md) and [`protocol.md`](protocol.md): how the system works, and
  the messages between device and backend.
- [`research/gateway-sandboxes.md`](research/gateway-sandboxes.md): gateway sandboxes tested
  first-hand. It corrects several points in `payment-gateways.md`.
- The two paper reviews of the October circuit:
  [digital](../hardware/main-board/reviews/2026-12-25-paper-review-digital/README.md) and
  [power](../hardware/main-board/reviews/2026-12-25-paper-review-power/README.md).
- The two reviews of the drawn schematic:
  [signals](../hardware/main-board/reviews/2026-12-25-schematic-review-signals/README.md) and
  [power](../hardware/main-board/reviews/2026-12-25-schematic-review-power/README.md).
- The software reviews of 25 December: [security](reviews/2026-12-25-security-review/README.md),
  [backend correctness](../backend/reviews/2026-12-25-correctness/README.md) and
  [firmware robustness](../firmware/reviews/2026-12-25-review-robustness/README.md). Each folder has a resolution file: what
  was fixed, how it is proved, and what is open.
- The board: [`floorplan.md`](../hardware/main-board/layout/floorplan.md) and
  [`routing.md`](../hardware/main-board/layout/routing.md). The case: [`case/README.md`](../case/README.md).

---

## Done

### 2 October 2026

- **Scope agreed.** The project is a counter device and its backend:
  - The device takes the amount on a keypad, draws a fresh UPI QR for each sale on its own screen,
    and announces the payment on a speaker.
  - The backend confirms payments only through the gateway's signed notification.
- **Founding decisions UP-001 to UP-005:**
  - a licensed gateway
  - a custom circuit board and 3D-printed case
  - Wi-Fi only
  - a public repository
  - the device draws the QR and the gateway keys stay on the server
- **Repository.** Created public at github.com/ramuroy/upi-soundbox, with secret scanning and push
  protection on, and `.gitignore` covering `.env`, keys and KiCad local files.
- **Gateway research.** Ten providers were compared against four needs: individual onboarding,
  a single-use fixed-amount UPI QR, the raw `upi://` string, and signed notifications. NPCI and
  RBI rules were summarised. Razorpay's load-bearing claims were checked a second time at source.
  Razorpay was chosen (UP-006).
- **Hardware research.**
  - Parts were chosen from guaranteed datasheet limits only.
  - Stock was checked at DigiKey India, LCSC and Evelta. LCSC look-alike parts are flagged, and
    the obsolete TI reference inductor was replaced.
  - Key ratings were re-checked in the primary datasheets.
- **Review fix.** The display backlight's four LEDs had shared one resistor. Each now has its own,
  sized to the datasheet's lower current figure (UP-014).
- **Owner decisions UP-007 to UP-011:**
  - no battery
  - run limited on a weak USB source
  - on-chip watchdogs are enough
  - 66 mm speaker
  - keep the keypad ESD arrays

### 3 October 2026

- **Razorpay costs checked.** No setup, annual or monthly fee. Fees are taken from each payment
  (0.99% or 2%, plus GST), and KYC may cost ₹199 + tax.
- **Account purpose questioned by the owner.** A live account is a merchant account and needs a
  real business behind it. The earlier advice to describe "counter collection" was withdrawn.
- **Test mode checked.** First-hand developer logs from August 2026 show that a fresh Razorpay test
  account has no QR Codes product. Razorpay is paused, and the gateway choice is reopened (UP-012).
- **Docs brought up to date.** Hardware decisions UP-013 to UP-017 recorded, all docs updated, and
  this status page added.

### 25 December 2026

- **Architecture and protocol written**, with test vectors and decisions UP-018 to UP-025. They
  are going ahead as recommended, on an instruction from the owner passed on by another session.
- **Gateway sandboxes tested.** Cashfree worked first-hand. Two limits: its sandbox QR holds a web
  link to a simulator, not a `upi://` string, and what its production QR holds is not verified.
- **Backend written** (`backend/`): sales, signed notifications counted once, the authenticated
  device link, a mock gateway and a device simulator.
- **Cashfree sandbox adapter written** (UP-026) and tested against recorded sandbox traffic. It has
  not called Cashfree itself yet: that needs the owner's own sandbox keys. 776 backend tests pass.
- **Device logic written** (`firmware/`): amount entry, keypad, device link, sale states,
  announcements, QR layout and USB power classes, tested on a PC with memory-error checking on.
- **The tests were tested.** Faults were planted on purpose: the backend tests catch 57 of 58 and
  the firmware tests 86 of 87. The two left over cannot happen in the running code.
- **Paper reviews of the October circuit.** Three blockers and ten major findings between them,
  some of them the same fault found twice. The main ones:
  - the USB-C sensing pins break a start-up rule of the ESP32
  - the speaker would not survive a failed amplifier
  - the 3.3 V regulator's tolerance is too wide for the parts it feeds
  - plugging in a 12 V charger can exceed the input protection's limit
- **Corrected board design written** ([`architecture.md`](../hardware/main-board/design/architecture.md),
  [`parts.md`](../hardware/main-board/design/parts.md)), decisions UP-027 to UP-033. All 91 review
  findings are answered one by one, and 73 scripted checks against datasheet limits pass. The input
  protection, the 3.3 V regulator and the speaker all changed.
- **Datasheet library**: 47 documents, listed with source and checksum in the manifests.
  The files themselves are not in the public repository, pending the owner's decision.
- **Voice sources and hosting compared.** Nobody has listened to the voices yet.
- **ESP-IDF application written** (`firmware/platform/`, `firmware/main/`; decision UP-034). All
  configurations build from a clean copy without warnings. In the emulator it passes sales with
  restarts and power cuts, refuses unknown authorities, wrong host names and wrong keys, and goes
  through Wi-Fi set-up, updates and a roll-back (`firmware/qemu/results/`). One earlier run failed
  at a power cut; the fault was in the test, and the run is kept with the explanation.
- **Schematic drawn** ([PDF](../hardware/main-board/schematic/output/soundbox-main-schematic.pdf)):
  91 parts, 65 nets. 14 checks compare it with the design record, the datasheets and the firmware's
  pin map, and catch all 24 faults planted to test them.
- **Schematic reviewed twice**, one half each, by readers who had not drawn it. No blocker, three
  major findings, all fixed the same day (UP-035): the amplifier was switched on while the chip
  resets, and a live 20 V charger could push two protection pins or the amplifier past their limits.
  Seven points that paper cannot prove are now tests for the first board.
- **Board laid out and routed** (UP-038): 90 × 178 mm, four layers, every net connected. 260 checks and KiCad's own rules
  pass, all 51 planted faults are found, and the maker's files were read back against the board. The owner's autorouter was
  tried on the last 39 connections; none of its copper is used.
- **Bring-up guide written** ([`bring-up/`](../hardware/main-board/bring-up/README.md)). Nobody has tried it.
- **Firmware, backend and security reviewed** by three independent readers. All three said: not ready for real money. The
  worst finding: the Repeat key played "payment received" for a sale nobody had paid.
- **The findings fixed** (UP-036, UP-037), except for the points under "What's left". Nobody has reviewed the fixes yet.
- **Case designed** (UP-040): two printed parts, 101 of 103 checks pass.
- **Parts can be bought** ([check of 25 December](../hardware/main-board/sourcing/2026-12-25/README.md)): everything is in stock
  for 5 and for 50 boards. Parts for one unit come to about ₹11,700 at 5 boards and ₹9,500 at 50, estimated.
- **Fuzz tests for the firmware** ([results](../firmware/host_tests/fuzz/results/README.md)): random input for the parsers and
  state machines. They found four faults in the firmware and three in the backend.
- **Indian approvals researched** ([`india-compliance.md`](research/india-compliance.md)). A prototype
  and a sandbox demo need nothing filed, as far as we found. A pilot needs three answers first. A sale very
  likely needs BIS registration. Research, not legal advice.

---

## What's left, in order

### 1. Software, can start at once on any PC

1. **A new independent look at the changed code.** All three reviews were made before the fixes.
2. **Five small faults that random testing found** ([list with proposed fixes](../firmware/host_tests/fuzz/results/README.md)). None can
   announce a false payment:
   - firmware: a number limit in `sb_json.c`, and a slow step up to a stronger charger in `sb_power.c`
   - backend: broken text from a device closes the link with the wrong code; an update address over 512 bytes makes every device
     reconnect without end; a very large wrong amount in an alert blocks a device (only the mock gateway can send one)
3. **Fuzz tests:** move the targets `link`, `sale` and `update` to the changed interfaces, then do the long runs.
4. **The QR screen after NPCI's guideline** (UP-039): larger QR, shop name and UPI ID under it.
5. **For the bench, in development builds only:** a test certificate authority, and a small menu with steady tone, fixed backlight,
   key numbers and charger readings. Points 4 and 5 are designed in the
   [firmware resolution](../firmware/reviews/2026-12-25-review-robustness/resolution.md), "Decided, not begun".
6. **Tests still missing:** an emulator run for "Not confirmed", and tests for the parts of the firmware close to the hardware.
7. **Backend:** container images named by digest and built once, the weekly check for known weaknesses, 11 of 58 planted faults that no
   longer fit the code, and a load test. Details: [security](reviews/2026-12-25-security-review/resolution-backend.md) and
   [correctness](../backend/reviews/2026-12-25-correctness/resolution.md) resolutions, section 3.
8. **Switch on the automatic tests on GitHub** ([`ci/`](ci/README.md)). Needs a right from the owner first.

### 2. Before the board is ordered

1. **A second person reviews the routed board:** power path, USB, converter, footprints against the datasheets.
2. **The owner's look at the open choices** in [`owner-decisions.md`](../hardware/main-board/design/owner-decisions.md), above all where
   the speaker fires and whether the keypad moves by 5 mm. Both change the board.
3. **Five questions to the board maker** ([`order-notes.md`](../hardware/main-board/layout/output/fab/order-notes.md)). Nobody has been asked.
4. **Order early:** display, key switches, key tops, speaker. They have the longest delivery times.

### 3. The case

1. Make the cable opening taller for angled plugs, then get to zero failed checks and run `check_case.py --prove`.
2. Print a test piece, then the case. The other steps are in [`case/README.md`](../case/README.md).

### 4. Needs the owner

1. **One sale in Cashfree's sandbox** with the owner's own sandbox keys (`backend/README.md` gives the command).
2. **Choose a voice by ear,** then record or make the clips and build the real voice pack. Four clips are new: "Last payment" and "Test", in
   English and Hindi.

### 5. With the first board

1. The tests in [`bring-up/`](../hardware/main-board/bring-up/README.md) and everything under "What only a board can prove" in
   [`firmware/README.md`](../firmware/README.md).
2. **Live demo.** Choose one of the UP-012 options: sandbox only, a real shop pilot, or a truthfully described account of the
   owner's own. A pilot needs the answers in UP-039 first.

## Open questions

| Question | How it gets answered |
|---|---|
| Does Cashfree's production QR hold a `upi://` string, and how long is it? | Only a live account shows it. Not verified. |
| Does a fresh Cashfree sandbox account allow this flow without extra approval? | The owner creates one and runs one sale |
| Does Razorpay's test mode return the raw UPI link its documents describe? | Two calls with the owner's test keys (`gateway-sandboxes.md`, section 8) |
| Does this device need BIS registration? | Very likely for sale. MeitY or BIS must say in which category, and whether a shop pilot counts as testing |
| Does the radio module have an Indian type approval (ETA)? | Search "ESP32-S3-WROOM-1" in [DoT's list](https://saralsanchar.gov.in/wpc_eta_report.php) (it asks for a captcha), or ask the seller |
| Does NPCI accept the QR on a device with a keypad? | Through the shop's gateway, before a pilot. Required for merchant QRs since 1 December 2026 |
| Maximum backlight current of the NHD-2.8 panel | Owner e-mails Newhaven |
| Can PCB Power assemble the leadless parts on a board this long? Their pages contradict each other | Ask PCB Power (question 3 in the order notes) |
| Is a conformal coat needed around the keys? | Pour water over the first printed case. The coat must not be silicone |
| Does the Wi-Fi reach far enough inside the case? Its plastic is 2.8 mm from the antenna; Espressif advises 15 mm | Measure the range with the first board in a printed case |
| How many devices can one server carry? | Not measured yet |

## Owner action items

- Decide whether the manufacturers' datasheet PDFs may go in this public repository (UP-041).
- Give the GitHub login the right to change workflows, so the tests run by themselves ([`ci/`](ci/README.md)).
- The work goes on with the recommendations UP-018 to UP-041, none of which the owner has confirmed one by one. Read them in
  [`decisions.md`](decisions.md) and say if any should change.
- Decide when `build-out` is merged into `main`.
- Create a Cashfree sandbox account when ready (no KYC needed for the sandbox itself).
- Listen to the voice samples and pick one.
- Choose where the backend is hosted ([`research/backend-hosting.md`](research/backend-hosting.md)).
  Real payments need a server in India, backups included. Decide who sees the server's error messages, and keep the
  master key and the backups in two different places.
- Look up the radio module's ETA (link in the table above). It matters before more than a few
  modules are bought: another module would mean a new board layout.
- *(When ready)* E-mail Newhaven about the backlight's maximum current.
- Do not start any merchant KYC for this project (UP-012).

## How to resume

**On another computer:**

```sh
git clone https://github.com/ramuroy/upi-soundbox && cd upi-soundbox
git checkout build-out

# in a copy that is already there:
git fetch && git checkout build-out && git pull
```

1. Read this page, then the status table at the top of [`decisions.md`](decisions.md).
2. Install what the part you work on needs, and run its tests before changing anything:

| Part | Needs | Test |
|---|---|---|
| Backend | [uv](https://docs.astral.sh/uv/); it fetches Python | in `backend/`: `uv sync`, then `uv run pytest -q` (4 minutes) |
| Firmware logic | `make`, `gcc`, `python3`, uv; on Fedora also `sudo dnf install libasan libubsan` | in `firmware/host_tests/`: `make test`. Without the two libraries: `make test-plain py` |
| Firmware for the chip and emulator | ESP-IDF v6.1.1 and Espressif's QEMU | [`firmware/README.md`](../firmware/README.md), "Build" and "Emulator" |
| Fuzz tests | gcc with the two libraries above | [`firmware/host_tests/fuzz/`](../firmware/host_tests/fuzz/README.md) |
| Schematic and board | KiCad 10.0.9 and the Python packages named in `routing.md`; the datasheets, see below | `sh tools/run-all.sh` in `hardware/main-board/schematic/` (3 minutes) and `hardware/main-board/layout/` (9 minutes) |
| Case | Python 3.12, `case/requirements.txt` | [`case/README.md`](../case/README.md) |

3. Get the datasheets: `python3 hardware/main-board/datasheets/fetch.py`. It downloads 38 of 47 and prints the addresses of the
   other nine, which must be opened in a browser.
4. Continue from step 1 of "What's left".
5. Never commit secrets. Gateway keys go in a local `.env` file, which git ignores.

**Not in git, on purpose:**

| What | Get it back |
|---|---|
| The makers' datasheet PDFs | `fetch.py`, step 3 |
| Test certificates and builds of the firmware | `python3 qemu/run.py certs`, then `./build.sh` |
| The placeholder voice pack | `tools/voicepack.py placeholder` in `firmware/` |
| The voice samples to listen to | [`voice-sources.md`](research/voice-sources.md), section 10, makes them again; the ones made so far are on the first computer |
| `local/`: raw logs and sandbox recordings with details that must not be public | Only on the first computer. The cleaned versions are in git. Nothing needs them |
