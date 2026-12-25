# Project status

*Last updated: 25 December 2026*

**Where things stand.** The backend and the firmware are written. The firmware runs in an emulator
against the real backend with a mock gateway: a sale from keypad to announcement, power cuts,
false servers, Wi-Fi set-up and updates. The circuit was corrected after two paper reviews. Its
schematic is drawn, checked by script and reviewed twice by independent readers; the board layout
comes next. Cashfree's sandbox is
the only one where a UPI QR, a simulated payment and a signed notification all worked first-hand.
No board exists, nothing has run on a real ESP32, and no real payment has been taken.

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

---

- **Parts placed on the board** ([floor plan](../hardware/main-board/layout/floorplan.md)): 90 × 178 mm,
  four layers. Routing is under way.
- **Bring-up guide written** ([`bring-up/`](../hardware/main-board/bring-up/README.md)). Nobody has tried it.
- **Firmware, backend and security reviewed** by three independent readers. All three say: not ready
  for real money yet. The fixes are being made, each with a test that fails on the old code.
- **Indian approvals researched** ([`india-compliance.md`](research/india-compliance.md)). A prototype
  and a sandbox demo need nothing filed, as far as we found. A pilot needs three answers first. A sale very
  likely needs BIS registration. Research, not legal advice.

---

## What's left, in order

1. **Owner's look at the board choices** in
   [`owner-decisions.md`](../hardware/main-board/design/owner-decisions.md). Work goes on with the
   recommended option in each.
2. **One real sale in Cashfree's sandbox** with the owner's own sandbox keys
   (`backend/README.md` gives the command).
3. **PCB layout,** then fabrication and assembly at PCB Power.
4. **Voice recordings** chosen by ear, then the real voice pack.
5. **Case:** the keypad drip island, at least 15 mm clearance around the antenna, the speaker
   mount, the display cable's path, and blank areas for the labels NPCI requires.
6. **First board on the bench:** everything under "What only a board can prove" in
   [`firmware/README.md`](../firmware/README.md).
7. **Live demo.** Choose one of the UP-012 options: sandbox only, a real shop pilot, or a
   truthfully described account of the owner's own.

## Open questions

| Question | How it gets answered |
|---|---|
| Does Cashfree's production QR hold a `upi://` string, and how long is it? | Only a live account shows it. Not verified. |
| Does a fresh Cashfree sandbox account allow this flow without extra approval? | The owner creates one and runs one sale |
| Does Razorpay's test mode return the raw UPI link its documents describe? | Two calls with the owner's test keys (`gateway-sandboxes.md`, section 8) |
| Is the new speaker (Visaton FRS 7) in stock in India? | Browser check before ordering. A larger stocked one is named in `owner-decisions.md` |
| Does this device need BIS registration? | Very likely for sale. MeitY or BIS must say in which category, and whether a shop pilot counts as testing |
| Does the radio module have an Indian type approval (ETA)? | Search "ESP32-S3-WROOM-1" in [DoT's list](https://saralsanchar.gov.in/wpc_eta_report.php) (it asks for a captcha), or ask the seller |
| Does NPCI accept the QR on a device with a keypad? | Through the shop's gateway, before a pilot. Required for merchant QRs since 1 December 2026 |
| Maximum backlight current of the NHD-2.8 panel | Owner e-mails Newhaven |
| Stock at Mouser, element14 and Robu | Browser check |
| Can PCB Power assemble the leadless packages? | Check with PCB Power |
| Conformal coat on the keypad zone? | Decide at case design |

## Owner action items

- Decide whether the manufacturers' datasheet PDFs may go in this public repository.
- UP-018 to UP-025 are going ahead as recommended. Read them in
  [`decisions.md`](decisions.md) and say if any should change.
- Create a Cashfree sandbox account when ready (no KYC needed for the sandbox itself).
- Listen to the voice samples and pick one.
- Choose where the backend is hosted ([`research/backend-hosting.md`](research/backend-hosting.md)).
  Real payments need a server in India.
- Look up the radio module's ETA (link in the table above). It matters before more than a few
  modules are bought: another module would mean a new board layout.
- *(When ready)* E-mail Newhaven about the backlight's maximum current.
- Do not start any merchant KYC for this project (UP-012).

## How to resume

1. Read this page, then the status table at the top of [`decisions.md`](decisions.md).
2. Run the tests: `backend/README.md` and `firmware/README.md` say how.
3. Continue from step 1 of "What's left".
4. Never commit secrets. Gateway keys go in a local `.env` file, which git ignores.
