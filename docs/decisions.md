# Decision log

**IDs:** these decisions were D-NNN until 6 Dec 2026 and are UP-NNN now, with the same numbers. Commit messages before that date still say D-NNN.

Each entry records what was decided, why, and what was given up. Newest entries go at the bottom.
A decision is changed by adding a new entry that replaces it, never by editing the old one. The
table below is the only part that is updated in place; it shows which decisions currently hold.

## Current status

| ID | Decision | Status |
|---|---|---|
| UP-001 | Real payments through a licensed gateway | **Partly replaced by UP-012.** Confirmation through the gateway's signed notification still holds. A live account in the owner's name is on hold. |
| UP-002 | Custom circuit board and 3D-printed case | Holds; board and case designed (UP-038, UP-040) |
| UP-003 | Wi-Fi only | Holds |
| UP-004 | Public repository from day one | Holds |
| UP-005 | Device draws the QR; gateway keys stay on the backend | Holds. Whether the raw string is available depends on the gateway chosen under UP-012. |
| UP-006 | Razorpay as the gateway | **Replaced by UP-012** |
| UP-007 | No battery | Holds |
| UP-008 | Weak USB power: run limited and warn | Holds; 500 mA is best effort (UP-029, recommended) |
| UP-009 | On-chip watchdogs count as hardware watchdogs | Holds; its speaker reasoning is corrected by UP-030 (recommended) |
| UP-010 | 66 mm speaker | Speaker part replaced by UP-030 (recommended) |
| UP-011 | ESD protection on the keypad | Holds; series resistors added by UP-032 (recommended) |
| UP-012 | Razorpay paused; find a no-KYC sandbox; no live merchant account just for the project | Holds |
| UP-013 | MCU: ESP32-S3-WROOM-1-N16 | Confirmed by the schematic reviews of 25 December 2026; owner may change it. Also: pins added by UP-031 and UP-033 (recommended) |
| UP-014 | Display: 2.8 in IPS panel, one resistor per backlight LED | Confirmed by the schematic reviews of 25 December 2026; owner may change it. Also: amended by UP-031 (recommended) |
| UP-015 | Audio: MAX98357A into 8 Ω | Confirmed by the schematic reviews of 25 December 2026; owner may change it. Also: speaker fault corrected by UP-030 (recommended) |
| UP-016 | Keypad: 16 sealed discrete switches | Confirmed by the schematic reviews of 25 December 2026; owner may change it. Also: pull-ups amended by UP-032 (recommended) |
| UP-017 | Power chain and protection | Confirmed by the schematic reviews of 25 December 2026; owner may change it. Also: eFuse, buck and CC sensing replaced by UP-027 to UP-029 (recommended) |
| UP-018 | Repository layout: `backend/`, `firmware/`, `hardware/main-board/`, `case/` | Going ahead as recommended (see note); owner may change it |
| UP-019 | Backend: Python, FastAPI, SQLite, one instance | Going ahead as recommended (see note); owner may change it; amended by UP-037 |
| UP-020 | Device link: WebSocket over TLS, per-device key, every frame authenticated | Going ahead as recommended (see note); owner may change it; amended by UP-036 and UP-037 |
| UP-021 | Late and mismatched payments are flagged, never refunded automatically | Going ahead as recommended (see note); owner may change it; amended by UP-037 |
| UP-022 | Wi-Fi set-up through the device's own access point and on-screen QR codes | Going ahead as recommended (see note); owner may change it; amended by UP-036 |
| UP-023 | Updates: two slots, signed images, automatic rollback | Going ahead as recommended (see note); owner may change it; amended by UP-036 |
| UP-024 | Firmware: ESP-IDF in C; device key in eFuse; logic tested on a PC | Going ahead as recommended (see note); owner may change it; amended by UP-036 |
| UP-025 | Gateway adapters behind one interface, with a built-in mock gateway | Going ahead as recommended (see note); owner may change it; amended by UP-037 |
| UP-026 | Cashfree's sandbox is the first real gateway adapter | Recommended; owner may change it. Not a choice of live gateway. |
| UP-027 | Power input: cut off a wrong charger instead of clamping it | Recommended; owner may change it |
| UP-028 | 3.2 V rail from a TPS629210 | Recommended; owner may change it |
| UP-029 | Charger detection through a divider; 500 mA operation is best effort | Recommended; owner may change it |
| UP-030 | 8 W speaker, no series resistor | Recommended; owner may change it |
| UP-031 | Display interface fixed pin by pin, Rev1B panels only | Recommended; owner may change it |
| UP-032 | Keypad: resistors in every line, 2.2 kΩ pull-ups | Recommended; owner may change it |
| UP-033 | Reset, boot and test access | Recommended; owner may change it |
| UP-034 | Firmware behaviour settled while the application was written | Row 1 replaced by UP-036; the rest: recommended; owner may change it |
| UP-035 | Changes after the independent schematic reviews | Recommended; owner may change it |
| UP-036 | Firmware and protocol changes after the reviews | Recommended; owner may change it. The QR screen and the bench aids in it are not built yet |
| UP-037 | Backend changes after the reviews | Recommended; owner may change it |
| UP-038 | Board layout: 90 × 178 mm, four layers, hand-drawn copper | Recommended; owner may change it. A second person must review the board before an order |
| UP-039 | Indian approvals: build the prototype, sell or lend nothing yet | Recommended; owner may change it |
| UP-040 | Case: a wedge of two printed parts, speaker firing down | Recommended; owner may change it. One design fault open |
| UP-041 | Makers' datasheets are listed, not published | **Owner's decision pending** |

**Note on "going ahead as recommended".** On 25 December 2026 another of the owner's working
sessions passed on his instruction to go ahead with recommendations. He has not read these entries
one by one or confirmed them directly here, so each stays open to change. UP-013 to UP-017 are not
covered by that. Two independent schematic reviews on 25 December 2026 confirmed them, with the changes in UP-035.

## UP-001 · Take real payments through a licensed payment gateway

*2 October 2026 · decided by the owner*

The device takes real money through a payment gateway account opened in the owner's name. All
development happens in the gateway's test mode. The finished demo takes real ₹1 payments.

**Why:** a plain QR that pays a personal UPI ID can't tell the shopkeeper who paid. The only
workarounds read bank SMS or e-mails, which break easily. A gateway reports every payment through
a signed notification and lets us query its status, and that confirmation is the core of the
project.

**Given up:** the owner must complete the gateway's KYC, and the gateway may charge a fee on each
payment.

## UP-002 · Custom circuit board and a 3D-printed case

*2 October 2026 · decided by the owner*

The hardware is our own board designed in KiCad, not a development kit wired to modules. The
owner's hardware rules apply:

- reliability and safety first
- then the fewest parts and the simplest circuit
- then parts in stock in India
- every rating taken from guaranteed datasheet limits
- the design checked on paper before layout, with no bench prototypes

**Why:** a dev-kit build shows less engineering and doesn't look or behave like a real product.

**Given up:** more design time, and every mistake costs a board revision.

## UP-003 · Wi-Fi only, no cellular

*2 October 2026 · decided by the owner*

The device connects over the ESP32's built-in Wi-Fi. A shop without Wi-Fi can use a phone hotspot.

**Why:** fewer parts and a simpler power supply. A 4G module would add a SIM, a data plan, an
antenna and current bursts of about 2 A.

**Given up:** commercial soundboxes work in shops with no Wi-Fi. This one won't, unless a later
revision adds cellular.

## UP-004 · Public repository from the first commit

*2 October 2026 · decided by the owner*

All work is public on GitHub from day one.

**Why:** a project history that anyone can follow is part of the portfolio.

**Consequence:** no secret may ever be committed. Gateway keys, Wi-Fi passwords and device keys
live only in local files that git ignores, or in the hosting platform's secret store. Secret
scanning and push protection are enabled on the repository.

## UP-005 · The device draws the QR itself; the gateway keys never leave the backend

*2 October 2026 · follows from UP-001 and the security goals*

The backend gets a raw `upi://pay?...` string from the gateway, and the device draws the QR from
that string on its own screen.

**Why:**

- A QR drawn from the string is sharp at any screen size.
- The device downloads a short string, not an image.
- The gateway's API keys stay on the server, where a stolen device can't expose them.

**Open:** whether the chosen gateway returns the raw string or only an image. This is part of the
gateway research in [`research/payment-gateways.md`](research/payment-gateways.md).

## UP-006 · Razorpay is the payment gateway

*2 October 2026 · decided by the owner*

The owner signs up with Razorpay as "Individual / Unregistered", then asks support to enable QR
Codes and the `qr_image_content` flag. The backend creates single-use, fixed-amount `upi_qr` codes
and confirms payment only through the signed `qr_code.credited` webhook.

**Why:** Razorpay is the only gateway whose own documentation shows all of these together:
- individual onboarding, with the website step skippable
- single-use, fixed-amount UPI QR codes
- the raw `upi://` string
- HMAC-SHA256 signed webhooks
- RBI authorisation for in-person payments

See [`research/payment-gateways.md`](research/payment-gateways.md).

**Given up:** test-mode QR codes can't be scanned, so the first full test is a live ₹1 payment.

**Fallback:** if Razorpay refuses the QR features, register on Udyam and apply to PhonePe Offline
Dynamic QR or PayU DBQR. Both return the raw string.

## UP-007 · No battery

*2 October 2026 · decided by the owner*

The board has no lithium cell. For power cuts, the device runs from any 5 V USB-C source, such as
a power bank or the USB port of a router mini-UPS that also keeps the Wi-Fi up.

**Why:** when mains fails, the shop's router usually fails too, so a battery in the device alone
can't take payments. Leaving it out saves 12–20 parts, a BIS-certified cell, a charger that must
stop charging above 45 °C, and the only fire risk the product would otherwise have.

## UP-008 · On weak USB power, run limited and warn

*2 October 2026 · decided by the owner*

The firmware reads the CC pins. If the source advertises only Default USB power (500 mA), as an old
USB-A charger with an A-to-C cable does, the device keeps working with the backlight dimmed and
the volume capped. It shows "Use a 5 V USB-C adapter for full volume".

**Why:** nobody is locked out, and the warning steers them towards the right adapter.

**Given up:** Wi-Fi transmit peaks may briefly exceed 500 mA on such a source. The reset
supervisor (TLV809E) handles any brownout cleanly.

## UP-009 · The ESP32-S3's on-chip watchdogs count as hardware watchdogs

*2 October 2026 · decided by the owner*

There is no separate watchdog chip. The chip's own watchdog timers (one RTC watchdog and two main
system watchdogs) reset the system if the firmware hangs.

**Firmware rule:** the firmware never disables them, and the bootloader watchdog stays on.

**Why:** these timers run independently of the CPU. The dangerous firmware faults are already
contained by other hardware:
- the eFuse limits current
- the speaker survives the amplifier's worst DC output
- the amplifier switches itself off whenever the MCU resets

A hang costs only availability, and the watchdog recovers it.

## UP-010 · 66 mm speaker

*2 October 2026 · settled by the owner's rule "reliability first"*

The speaker is the PUI AS06608PS-R (66 mm, 8 Ω, 5 W maximum).

**Why:** if the firmware fails, the amplifier can put up to 4.45 W of DC or square wave into the
speaker. The 66 mm speaker survives that. The 40 mm alternative is rated 4 W maximum and would not.

**Given up:** a bigger, heavier case (204 g speaker).

## UP-011 · Keep ESD protection on the keypad

*2 October 2026 · settled by the owner's rule "reliability first"*

Two TPD4E05U06 arrays protect the keypad rows and columns, in addition to the switches' ground
terminals.

**Why:** the ESP32's pins are rated for only 2 kV of static (human-body model), and Omron gives no
static rating for the switches' ground terminal. Paper can't close that risk without the arrays.

**Given up:** two extra parts.

## UP-012 · Pause Razorpay; develop on a sandbox that needs no merchant KYC

*3 October 2026 · agreed with the owner · replaces UP-006 and the live-account part of UP-001*

Nobody opens a live merchant account for this project. Development moves to whichever gateway
sandbox provides all three of these without merchant KYC:

- a per-sale, fixed-amount UPI QR code returned as a raw `upi://` string
- a way to simulate the customer's payment
- a signed payment notification

Candidates to check: Setu, Cashfree, PhonePe and Decentro. The owner may also ask Razorpay support
whether it will enable QR Codes, `qr_image_content` and the BharatQR test-payment route on a
test-mode account before KYC.

**Why:**

- **Razorpay's test mode can't support development.** A fresh test account does not have the QR
  Codes product. First-hand developer logs from August 2026 show the QR Codes endpoint answering
  "URL not found" on a plain test account, and the only server-side test-payment route needs a
  support ticket. See section 10 of
  [`research/payment-gateways.md`](research/payment-gateways.md). UP-006 assumed test mode would
  cover development, and that was wrong.
- **A live account is a merchant account.** KYC asks what you sell, and RBI requires the gateway to
  check that payments match the business declared. The owner doesn't run a shop, so describing
  "counter collection" would be untrue. An earlier suggestion in this project said exactly that,
  and is withdrawn here. Paying your own merchant account has no sale behind it.

**Still holds from UP-001:** a payment is confirmed only by the gateway's signed notification, and
there is never a fallback to a personal UPI ID.

**Live demo, to decide later.** One of:

- **(a) Sandbox-only demo,** clearly labelled as test mode.
- **(b) Pilot in a real shop,** whose owner opens the account in their own name. Their business is
  real, so the description is true.
- **(c) The owner's own account,** described truthfully as "individual developer testing a UPI
  payment terminal", if a gateway approves it knowing that.

**Facts checked on 3 October 2026 for the record:**

- **Razorpay charges no setup, annual or monthly fee.** Fees are deducted from each payment: "UPI
  QR (standard)" 0.99%, or a 2% "platform fee" line (which one applies is unverified), plus 18% GST.
- **KYC processing** may cost ₹199 + tax.
- **Test mode** is free and needs no KYC.

## UP-013 · MCU: ESP32-S3-WROOM-1-N16

*2 October 2026 · proposed in hardware research, accepted in review*

**Why:**

- It is the only candidate with enough pins. The board needs 22 GPIO; the C3 has 15, and the C6
  has 23 only by using its strapping pins.
- It has Secure Boot v2, XTS-AES-256 flash encryption and hardware crypto.
- Native USB means no USB-to-serial chip.
- 16 MB of flash holds two 3 MB firmware slots plus two copies of the voice pack (about 3.8 MB of
  English and Hindi audio).

**No PSRAM:** the octal-PSRAM variants are rated only to 65 °C ambient, against 85 °C for the N16
(module datasheet Table 1-1), and nothing in the design needs PSRAM.

See [`research/hardware-components.md`](research/hardware-components.md) section 1.

## UP-014 · Display: 2.8 in IPS panel, with one resistor per backlight LED

*2 October 2026 · proposed in hardware research; backlight drive changed in review*

The display is the Newhaven NHD-2.8-240320AF-CSXP-F (2.8 in IPS, 240×320, 4-wire SPI) on a Molex
54132-4062 FPC connector.

**Why this panel:**

- It has a real datasheet with min/max limits.
- QR codes up to version 8 (payloads up to 192 bytes) get 0.72 mm modules, readable by a 1080p
  phone camera at about 50 cm.
- E-paper was rejected: a full refresh takes 5 s, the maker recommends at least 180 s between
  refreshes, and it is rated only 0–50 °C.

**Changed in review:** each of the four backlight LED cathodes gets its own 130 Ω resistor,
replacing the draft's single shared 22 Ω.

- Parallel LEDs with no resistor of their own don't share current: the one with the lowest
  forward voltage takes the most and ages first.
- The datasheet gives two different current figures (100 mA and 160 mA) and no maximum, so the
  design respects the lower one until Newhaven confirms otherwise.

**Given up:**

- **Single source.** The panel is stocked only at DigiKey India, with an 18-week lead time.
- **Brightness.** About 390 cd/m² nominal, against up to 1000. If Newhaven confirms 160 mA, only
  the resistor value changes; the footprint stays the same.

**Requirement on the backend:** the QR payload must be at most 192 bytes.

## UP-015 · Audio: MAX98357A amplifier into an 8 Ω speaker

*2 October 2026 · proposed in hardware research, accepted in review*

**Why:**

- **Simple interface.** Audio goes in over I2S, with no master clock and no register setup.
- **Silent when the MCU resets.** The amplifier's own SD_MODE pull-down holds it off.
- **8 Ω, not 4 Ω.** With 8 Ω the worst-case fault current is 0.84 A, inside the amplifier's
  ±1.6 A absolute maximum; a 4 Ω speaker would exceed it.

The speaker choice itself is UP-010.

**Given up:** the amplifier's output power is specified only as a typical value, so the loudness
margin rests on typical figures.

## UP-016 · Keypad: 16 sealed discrete switches

*2 October 2026 · proposed in hardware research, accepted in review*

The keypad is a 4×4 matrix of 16 Omron/Aratas B3W-4150 switches (IP67, rated for at least
3 million presses, with a ground terminal), B32 key tops, and 2.7 kΩ column pull-ups.

**Why:**

- **The Grayhill sealed keypad was rejected:** it is rated only IP42, has hex legends, and costs
  ₹8,246 against about ₹1,970 for 16 switches and caps.
- **Capacitive pads were rejected:** water causes false touches, and the chip has only 14 touch
  channels.
- **The pull-ups** keep contact current at 1 mA or more, inside the silver contacts' 1–50 mA
  rating.

**Given up:** 16 holes in the case top. The spill path is handled in the case design: a raised
key island, a drip gutter, and possibly a conformal coat.

## UP-017 · Power chain and protection

*2 October 2026 · proposed in hardware research, accepted in review*

The chain from USB-C to the 3.3 V rail:

- **USB-C sink:** a 5.1 kΩ Rd resistor on each CC pin. The ADC reads the CC voltage to learn
  the source's current limit (UP-008).
- **TPS259531 eFuse:**
  - 2 A current limit.
  - Overvoltage clamped to 5.7 V; input rated to 20 V.
  - Its EN pin goes through a 200k/100k divider, because EN's absolute maximum is 7 V.
- **TPS62162 3.3 V buck** with a Murata DFE252012F-2R2M=P2 inductor, replacing TI's reference
  inductor, which is obsolete.
- **TLV809EA29 reset supervisor** on CHIP_PU. Espressif recommends one where power is cut often.
- **TPD4E05U06 ESD protection** on the USB lines.

**Left out on purpose:**

- **A VBUS TVS diode.** A 5–6 V TVS would turn a survivable 9–18 V adapter fault into a destroyed
  diode.
- **A USB-to-serial chip and BOOT/RESET buttons.** USB Serial/JTAG enters download mode by
  itself, and a GPIO0 test pad covers recovery.
- **An LDO.** It would dissipate 1.14 W.

**Adapter:** a 5 V USB-C adapter that advertises at least 1.5 A. Worst-case draw is 1.40 A, even
if the firmware fails.

**Residual risk:** ESD protection on VBUS rests on a capacitor-charge calculation, not a datasheet
rating, and must be confirmed in testing.

## UP-018 · Repository layout

*25 December 2026 · set in the architecture work · owner review pending*

| Folder | Holds |
|---|---|
| `docs/` | Status, decisions, architecture, protocol, research |
| `backend/` | The Python service, its tests and the device simulator |
| `firmware/` | The ESP-IDF project, its components and their PC tests |
| `hardware/main-board/` | The KiCad project and `datasheets/` with its manifest |
| `case/` | The 3D-printed enclosure |

**Why:** one folder per deliverable in the README's roadmap, so each can be built and tested on
its own. The board gets its own sub-folder because the owner's datasheet rule is per board.

## UP-019 · Backend: Python, FastAPI, SQLite, one instance

*25 December 2026 · set in the architecture work · owner review pending*

The backend is one Python process: FastAPI on uvicorn, SQLite in WAL mode on a persistent disk,
no ORM, no message broker. See [`architecture.md`](architecture.md) section 5.

**Why:** the fewest moving parts that still give real database transactions, which the
exactly-once rule needs. There is no database server or broker to run, secure and pay for.

**Given up:** no horizontal scaling and no zero-downtime restart. A restart costs a few seconds,
during which devices reconnect and the gateway retries its notifications. Nothing is lost,
because confirmed payments wait in a database outbox.

**Not decided:** where it is hosted. That has a monthly cost and is the owner's choice.

## UP-020 · Device link: WebSocket over TLS, a per-device key, every frame authenticated

*25 December 2026 · set in the architecture work · owner review pending*

The device opens one long-lived WebSocket over TLS to the backend. On top of TLS, the two sides
prove themselves to each other with a 32-byte per-device key, derive a session key, and put an
HMAC-SHA256 tag with a running counter on every frame. The exact format is in
[`protocol.md`](protocol.md).

**Why:**

- The device is behind a shop router, so it must open the connection; a WebSocket then lets the
  backend push "paid" at once.
- TLS alone is not enough for the project's main promise. A rogue access point with a mis-issued
  certificate, or the hosting platform's own proxy, sits inside TLS. With the extra layer, forging
  a "payment received" needs the device's own key.
- A recorded message can't be replayed: counters within a connection, fresh keys for each new one.

**Rejected:**

- **MQTT:** needs a broker, one more service to run and secure.
- **HTTPS polling:** a TLS handshake per request, and the announcement would lag.
- **Public-key signatures from the backend (Ed25519):** the device would hold no secret that can
  forge messages, but it needs an extra crypto library on the device and a signing key to manage.
  The shared key's weakness, a leaked database, is closed by storing device keys encrypted under a
  master key kept outside the database.
- **TLS client certificates:** most hosting platforms end TLS at their proxy, so the certificate
  never reaches the application.

**Given up:** the backend must hold each device's key (encrypted). Whoever controls the backend
controls every device's announcements. The backend is the root of trust and is kept small.

## UP-021 · Late and mismatched payments are flagged, never refunded automatically

*25 December 2026 · set in the architecture work · owner review pending*

- A payment that arrives after its sale expired or was cancelled is recorded as late and announced
  on the device as "late payment received", in a different tone from a normal sale.
- A payment whose amount differs from the sale's is recorded as a mismatch and shown as a warning.
  It is never announced as a successful sale.
- Version 1 issues no refunds by itself. The shop refunds through the gateway's own dashboard.

**Why:** a customer may be entering their PIN at the moment the QR closes, so late payments will
happen. Dropping one silently would lose the shop's money or the customer's. A refund moves money
and every gateway does it differently, so it waits until a real gateway is live and tested.

## UP-022 · Wi-Fi set-up through the device's own access point and on-screen QR codes

*25 December 2026 · set in the architecture work · owner review pending*

With no Wi-Fi stored, the device starts its own access point with a random password and shows a
Wi-Fi QR code for it. The shopkeeper's phone joins by scanning, then opens a set-up page served by
the device and enters the shop's Wi-Fi details.

**Why:** it needs no app and works on any phone. The keypad has no letters, so a Wi-Fi password
can't sensibly be typed on the device. The access point's password is shown only on the device's
screen, so only someone standing at the device can use it.

**Rejected:** Espressif's BLE provisioning (needs their app); Wi-Fi Easy Connect (no iPhone
support).

## UP-023 · Updates: two slots, signed images, automatic rollback

*25 December 2026 · set in the architecture work · owner review pending*

- Firmware and the voice pack each have two slots. A new one is written to the unused slot and
  switched to only after its checksum, and for firmware its Secure Boot signature, are verified.
- New firmware must complete a device-link handshake within 5 minutes of its first start, or the
  bootloader returns to the previous slot.
- An anti-rollback counter in eFuse blocks older, vulnerable images.
- Updates happen only when no sale is open.

**Why:** a failed update must never leave a shop without a working device, and an attacker must
not be able to install old firmware with a known hole.

## UP-024 · Firmware: ESP-IDF in C; device key in eFuse; logic tested on a PC

*25 December 2026 · set in the architecture work · owner review pending*

- The firmware is an ESP-IDF project in C, with no Arduino layer.
- Each device's key is burned into a read-protected eFuse block and used only through the chip's
  HMAC peripheral, so no software can read it. Development builds may keep the key in NVS, and say
  so on the screen.
- Everything that is pure logic (amount entry, the sale state machine, the device link, voice clip
  sequences, QR layout, keypad debounce, the USB power policy) is written without hardware calls
  and tested on a PC.

**Why:** Secure Boot, flash encryption, the HMAC peripheral, two-slot updates and the watchdogs
are all supported directly in ESP-IDF. Testing on a PC is the only testing possible before a
board exists (UP-002 allows no bench prototypes), and it stays useful afterwards.

**Given up:** burning eFuses cannot be undone, so a board used for release testing can't go back
to development.

## UP-025 · Gateway adapters behind one interface, with a built-in mock gateway

*25 December 2026 · set in the architecture work · owner review pending*

The backend talks to a payment gateway only through an adapter with five operations: create a QR,
close it, verify a notification, query its status, and (sandbox only) simulate a payment. A mock
gateway inside the backend implements the same interface.

**Why:**

- UP-012 left the gateway open. Everything else can be built and tested now, and the real gateway
  becomes one new file.
- The mock gateway makes a full demo possible with no account at all. Its QR strings name a payee
  that no UPI app can resolve, so a phone that scans one cannot send money anywhere.

**Given up:** the mock proves the backend's logic, not any real gateway's behaviour. Nothing may
be claimed about real payments until an adapter has run against a real sandbox.

## UP-026 · Cashfree's sandbox is the first real gateway adapter

*25 December 2026 · recommended after the sandbox research · owner may change it*

The backend gets an adapter for Cashfree's Payment Gateway, used against its sandbox. This does not
choose a live gateway and opens no merchant account (UP-012 stands).

**Why:** it is the only sandbox where all three needs worked first-hand: a UPI QR for one sale, a
simulated payment and a signed notification
([`research/gateway-sandboxes.md`](research/gateway-sandboxes.md), section 3).

**What it means for the device:**

- The sandbox QR holds a web link to a simulator. The device draws only `upi://` strings and that
  rule stays, so sandbox sales show a stand-in QR that no UPI app can pay.
- One payment attempt lives at most 3 minutes. The device counts down at most 140 seconds, whatever
  sale time the shop is set to.
- Cancelling does not stop a customer who already has the QR open. Such a payment arrives late and
  is announced as late (UP-021).

**Given up:** nothing is proven about production. What its QR holds, and whether a new account gets
the QR channel at all, are not verified. The adapter is tested against recorded traffic and has not
yet called Cashfree itself.

**Fallback:** Razorpay's UPI link in test mode, if two calls with the owner's test keys show that it
works.

## UP-027 · Power input: cut off a wrong charger instead of clamping it

*25 December 2026 · recommended after the paper reviews · owner may change it*

Replaces the eFuse and VBUS parts of UP-017.

- **TPS25974LRPWR eFuse** in place of the TPS259531. It switches the terminal off above 5.59–5.88 V and survives 28 V at
  its input.
- **Current limit 1.55–1.905 A**, down from 2 A. An overload or short latches the power off until the cable is unplugged.
- **Start threshold:** 499k/200k divider. On by 4.57 V, off between 3.52 V and 4.17 V.
- **Damping:** two 2.2 Ω resistors in series with the input capacitor, and 0.1 µF at the eFuse.
- **10 nF on the lockout pin**, so plug-in ringing does not lock out a good charger.

UP-035 later changed the damping to 2.7 Ω and the lockout capacitor to 4.7 nF, and added one at the enable pin.

**Why:** the old part turns extra voltage into heat. On a 12 V adapter it would sit near 149 °C. Its 20 V limit is also
passed when a live 12 V cable is plugged in.

**Given up:** after a real over-voltage trip the terminal may need a replug. It acts about 0.1 ms late.

**Still left out on purpose:** a VBUS TVS. The 28 V part and the damping hold a live 21 V plug-in to 26.1 V.

**Residual risk:** ESD on VBUS still rests on a calculation. Mains-surge immunity is not claimed.

**Corrects UP-017:** the worst-case draw is not 1.40 A. Normal audio peaks reach 1.29 A; a speaker fault reaches 1.58 A.

## UP-028 · 3.2 V rail from a TPS629210

*25 December 2026 · recommended after the paper reviews · owner may change it*

Replaces the buck in UP-017.

- **TPS629210DRLR** with 43.2k/10.0k 0.1 % feedback resistors and forced PWM. The rail is 3.135–3.239 V.
- The Murata DFE252012F-2R2M=P2 inductor stays.

**Why:** the ESP32-S3 must not write eFuses above 3.3 V, and the panel's logic supply also stops at 3.3 V. The TPS62162
can reach 3.43 V. The supervisor needs at least 3.034 V. Only a tight regulator fits between them.

**Given up:** about 5 mA more idle current, and two resistors.

**Firmware rule:** write eFuses only with the radio, audio and backlight off. TI gives load-step behaviour as typical
pictures only.

## UP-029 · Charger detection through a divider; 500 mA operation is best effort

*25 December 2026 · recommended after the paper reviews · owner may change it*

Amends UP-008 and the USB-C sink part of UP-017.

- Each CC pin keeps its 5.1 kΩ resistor. The ADC now reads it through 100k/100k with 0.1 µF at the pin.
- Firmware makes one decision: a 500 mA source, or 1.5 A and above.
- On a 500 mA source the terminal starts dark and silent, then runs with a dim screen and quieter sound.

**Why:** a 3 A charger puts CC at 1.31–2.04 V. Espressif forbids 1.4–2.0 V on an ADC pin during start-up, so the
recommended charger broke the rule at every start.

**Given up:** any promise that 500 mA is enough. It depends on Espressif's typical Wi-Fi current. The real minimum source
is 1.5 A.

## UP-030 · 8 W speaker, no series resistor

*25 December 2026 · recommended after the paper reviews · owner may change it*

Replaces the speaker in UP-010 and corrects the reasoning in UP-009 and UP-015.

- **Visaton FRS 7 - 8 OHM** (article 2012), 8 W, in place of the PUI AS06608PS-R.

**Why:** the amplifier can put full DC on the speaker if its clocks stop. That is up to 6.0 W. The PUI speaker is rated
4 W; its "5 W" is a short peak, not a continuous rating. The claim that it survives the worst DC was wrong.

**Alternative not taken:** a 2.2 Ω resistor in series with the PUI speaker. If the speaker lead shorts, the resistor can
take 8 W without opening.

**Given up:** about ₹890 a unit and 3 mm of depth. DigiKey India's stock is not confirmed. No maker rates a speaker for DC
with a still coil.

## UP-031 · Display interface fixed pin by pin, Rev1B panels only

*25 December 2026 · recommended after the paper reviews · owner may change it*

Amends UP-014 and the pin map under UP-013.

- All 40 pins are assigned in [`design/architecture.md`](../hardware/main-board/design/architecture.md), section 4.
  Connector circuit = 41 − panel pin.
- Accept only panels marked Rev1B.
- The mode straps share one 1.02 kΩ resistor to 3.3 V. Chip select and reset get 5.1 kΩ pull-ups.
- Data out goes to GPIO41 and the tearing signal to GPIO42.
- The backlight stays at 130 Ω per cathode. 68 Ω must not be used.

**Why:** the panel's pin 11 is printed "DCX" but is the clock in SPI mode, and pin 12 is printed "WRX" but is data/command.
A Rev1A panel has no SPI and would short the 3.3 V rail.

**Given up:** older panel stock.

## UP-032 · Keypad: resistors in every line, 2.2 kΩ pull-ups

*25 December 2026 · recommended after the paper reviews · owner may change it*

Amends UP-011 and UP-016. The B3W-4150 switches stay.

- 49.9 Ω in each of the eight lines, between the ESD arrays and the ESP32-S3.
- Column pull-ups become four single 2.2 kΩ resistors. Contact current is 1.21–1.53 mA.
- The switches are soldered after reflow, by hand or selective solder. The first assembled board is checked before the
  rest are built.

**Why:** the ESD arrays clamp at about 10 V, too high for the ESP32-S3 alone. With the 3.2 V rail, 2.7 kΩ would fall to
0.99 mA, under the switch's 1 mA minimum.

**Case rule:** UP-016 allows a conformal coat. It must not be silicone, and no silicone sealant or wire may be used in the
case: Omron warns that silicone near the switch can stop the contacts from working.

**Firmware rule:** rows are open drain and idle rows are released. No new key counts while more than two are down.

## UP-033 · Reset, boot and test access

*25 December 2026 · recommended after the paper reviews · owner may change it*

Amends UP-013 and UP-017.

- 5.1 kΩ pull-up on GPIO0. 1.02 kΩ between the supervisor and CHIP_PU, so a fixture can reset the board.
- 22 Ω in each USB data line and in the display clock.
- 40 labelled test points. Six of them form a fixture row: 3V3, GND, CHIP_PU, BOOT, U0TXD, U0RXD.
- No copper on GPIO3, GPIO45 and GPIO46.

**Why:** a blank module can be flashed over USB only with GPIO0 held low, and nothing could pull CHIP_PU low.

**Exception to the owner's test-point rule:** the three unused straps have weak pulls of no guaranteed strength. A pad would
only add a way to upset them.

## UP-034 · Firmware behaviour settled while the application was written

*25 December 2026 · recommended while writing the ESP-IDF application · owner may change it*

Fills in points that UP-022 to UP-024 left open. Details are in `docs/architecture.md` section 6 and `firmware/README.md`.

| Point | Choice | Why |
|---|---|---|
| Power fails right at an announcement | Announce, then store, then acknowledge. A payment may be announced again after the restart | Storing first could lose a payment without anyone knowing |
| Factory reset | Clear and Enter held for 8 seconds from power-on. The identity and the last payment number stay | Two keys far apart, not pressed by accident. The device still works with the same backend |
| Set-up access point | Closes after 10 minutes without use if opened from the menu. Stays open when no Wi-Fi is stored | An open door only while it is needed |
| Unattended updates | 03:00 to 04:00 Indian time, after 10 idle minutes. Up to three tries, an hour apart | No shop sells then |
| QR contents | Only `upi://` strings are drawn | A faulty server cannot make the counter show a web link |
| Trusted certificate authorities | Let's Encrypt and Google Trust Services only | Few authorities, and the ones the likely host uses |
| eFuse key blocks | All six assigned, with a spare signing key from the first day | A slot left empty is revoked for good at the first start |

**Given up:** Cashfree's sandbox QR holds an `https://` link, so that sandbox can be tested with the device simulator but not
shown on the device's screen. A host with another certificate authority needs a firmware update first.

## UP-035 · Changes after the independent schematic reviews

*25 December 2026 · recommended after two independent reviews of the drawn schematic · owner may change it*

Amends UP-027, UP-031 and UP-032. One part more, one part less.

- **Amplifier enable moves from GPIO39 to GPIO47.** GPIO39 has a pull-up while the chip resets, so the amplifier was on
  at every start.
- **10 nF at the eFuse's enable pin.** A live 20 V charger would push that pin to 8.1 V; it stands 6.5 V.
- **Lockout capacitor 4.7 nF instead of 10 nF.** The terminal cuts off a runaway charger twice as fast.
- **Damping resistors 2.7 Ω instead of 2.2 Ω.** About 1 V more margin when a live 20 V charger is plugged in.
- **The pull-up on the display's reset line goes.** It had no use.
- **A key is refused only if it could be a phantom.** This replaces "no new key counts while more than two are down".

**Given up:** nothing in use. The lockout capacitor is a compromise: a charger that runs away faster than 2.5 V per
millisecond can still pass the amplifier's 6 V limit for about 50 microseconds.

**Paper cannot prove** that the input survives a live 20 V plug-in with every cable. The first board gets that test.

## UP-036 · Firmware and protocol changes after the two independent reviews

*25 December 2026 · recommended after the robustness and security reviews · owner may change it*

Replaces row 1 of UP-034 and adds to UP-020 and UP-022 to UP-024. Finding by finding:
[robustness](../firmware/reviews/2026-12-25-review-robustness/resolution.md),
[security](reviews/2026-12-25-security-review/resolution-firmware.md). The messages are in [`protocol.md`](protocol.md).

**Payments and sound**

| Choice | Why |
|---|---|
| A payment counts as handled only when its announcement was heard to the end. Then it is stored, then acknowledged | Before, a power cut during the sound could lose a payment without a word |
| If the speaker fails three times, the payment stays on the screen with "No sound" until a key is pressed | A dead speaker must neither hide a payment nor block the shop |
| Repeat does nothing while a sale is open. It has its own tone and the words "Last payment", and is forgotten after 2 minutes | It had played "payment received" for a sale nobody had paid. A customer could have used that |
| At most one repeat waits, and a payment goes first | Pressing Repeat many times had held up a real payment |
| A note in flash before every sound. If the terminal restarts during a sound, the next one is quieter and darker; after three times it stays silent and shows the payment | On a weak charger the announcement itself can cause the restart, again and again |
| Payments older than 10 minutes, and alerts, stay on the screen until a key is pressed | Nobody may be looking when they arrive |

**What the screen may claim**

| Choice | Why |
|---|---|
| "Not paid" needs the server's word. Otherwise: "Not confirmed. Check before you ask again" | A sale that is only missing after a reconnect may have been paid |
| "TEST" on every screen of a sale and in the announcement when the gateway is a test one. Nothing is announced before the server has said which it is | A simulated payment must not sound like money |
| The first digit after a finished sale starts the next amount | It had been lost: 57 rupees typed, 7 asked for |

**Link and device**

| Choice | Why |
|---|---|
| Message numbers only have to grow. The device reports its highest one, and refuses numbers above 2^53 − 1 | A restored server is noticed, and one bad number cannot block a device for good |
| A stored Wi-Fi network is never given up | The shop's router may be off for a night |
| An update is refused after 3 failed trials with a network, or 6 in all, not after the first | A short outage had blocked a good update |
| A release device checks at every start that its protection is on, and does not sell otherwise | A board with a readable key looks like any other |
| If the server's certificate is only "not valid yet", the clock moves to its first day. That connection is still refused | A terminal that lay in a drawer for months could otherwise never connect |

The version of the protocol stays 1, because no device exists yet.

**Given up:** a payment may be heard twice, once cut short, if the power fails during the announcement.

**Left open on purpose:** the menu has no PIN (`owner-decisions.md`, point 13).

**Decided, not built:** the QR screen after NPCI's guideline, a test certificate authority and a small test menu for the bench. The
design is in the robustness resolution.

**Not proven:** whether the quieter steps are low enough for a weak charger. Only a board can show it.

## UP-037 · Backend changes after the two independent reviews

*25 December 2026 · recommended after the security and correctness reviews · owner may change it*

Amends UP-019 to UP-021 and UP-025. Finding by finding:
[security](reviews/2026-12-25-security-review/resolution-backend.md),
[correctness](../backend/reviews/2026-12-25-correctness/resolution.md).

| Choice | Why |
|---|---|
| Message numbers come from the clock, in milliseconds, and always grow. A device reports its highest number when it connects | After a restored backup the numbers would start again too low, and the device would ignore real payments without a word |
| "Not paid" only when the gateway has said so. If it answers "pending", it is asked again after 30 seconds. If it cannot say, the sale closes as "Not confirmed" | A shopkeeper who reads "not paid" asks for the money a second time |
| Only an answered status check counts, at most three per sale. A call without an answer is repeated for about 3 days, then an error is logged | NPCI limits status checks. A network fault must not use them up |
| The age of a payment counts from the payment, by the gateway's time | A payment from hours ago must not be spoken as one of now |
| A correct proof from a device is never refused because of other people's failures. In production the server does not trust every proxy | An attacker could otherwise lock out honest shops |
| Nothing waits for a slow device, gateway or request. Each has a time limit | One stuck device had stopped the checks for every shop |
| The mock gateway needs a second setting in production, and devices show "TEST" | A simulated payment must never pass for a real one at a counter |
| Payer names and handled messages are deleted after 400 days. Sales and amounts stay | Personal data is kept no longer than needed; the books stay complete |
| Backup, restore, a new master key and a repeated status check are commands with written steps. One server per database | Copying the database by hand can give a damaged copy |

**Given up:** a sale can stay in "Checking payment" for about 90 seconds. A new server version cannot start before the old one
has stopped.

**Remains:** if the database and the master key leak together, every device needs a new board, because its key is burnt into the
chip. Keep the two in different places.

## UP-038 · Board layout: 90 × 178 mm, four layers, copper drawn by hand as text

*25 December 2026 · recommended while the board was laid out · owner may change it*

Adds to UP-002. Details: [`floorplan.md`](../hardware/main-board/layout/floorplan.md),
[`routing.md`](../hardware/main-board/layout/routing.md), [`fabrication.md`](../hardware/main-board/layout/fabrication.md).

| Choice | Why |
|---|---|
| Four layers, with layer 2 as unbroken ground | The USB pair and the converter need a solid return path. Two layers cannot give one |
| 90 × 178 mm, about a third of it empty | Reliability comes before size. Nothing is squeezed |
| Antenna in a cut-out of 35 × 6 mm at the top right corner, no metal within 15 mm | Espressif's advice for the module. Radio range cannot be repaired later |
| Display turned by 180°, its tail straight into the connector. The firmware turns the picture back | No fold in the tail, and no part under it |
| Speaker behind the display, firing away from the front | Firing to the front needs about 70 mm more board or case |
| All 40 test pads and the speaker connector on the back | One fixture reaches every pad from one side. The connector is too tall for the front |
| The filter capacitors of the two charger-sensing lines stand up to 27 mm from the module, not at its pins | The antenna rule leaves no room there. The signal is slow; the firmware reads it before the radio starts |
| Vias of 0.30 mm in 0.70 mm pads, tracks of 0.20 mm or more except the USB pair (0.16 mm) | Well above the board maker's minimum |
| Laminate of flammability class V-0 | The copper before the input protection sees whatever a charger gives. A test lab will ask for the certificate |
| Copper written as text and laid by script; every rule checked, the checks tested with 51 planted faults | Every change can be read, repeated and checked |

**The owner's autorouter was tried and none of its copper is used.** It left 2 to 4 of 39 connections open and took longer ways: 123 mm and
8 vias against 51 mm and 2 vias for the audio clock. It named the narrow place correctly, which helped the hand routing.

**Given up:** a smaller and cheaper board.

**Before an order:** a second person reviews the board, and the board maker answers five questions
([`order-notes.md`](../hardware/main-board/layout/output/fab/order-notes.md)). Neither has happened. Heating, impedance and radio range are
calculated, not measured.

## UP-039 · Indian approvals: build the prototype now, sell or lend nothing before the answers are in

*25 December 2026 · recommended after the approvals research · owner may change it*

Research, not legal advice: [`research/india-compliance.md`](research/india-compliance.md).

- **Prototype and sandbox demo:** go ahead. Nothing has to be filed, as far as we found.
- **Pilot in a shop:** first three answers: the radio module's Indian type approval (ETA), NPCI's approval of the QR screen through the
  shop's gateway, and whether MeitY counts a pilot as testing.
- **Sale:** very likely needs BIS registration first.
- **The QR screen will follow NPCI's guideline** as far as the panel allows: a QR of at least 60 % of the design's height, with the shop's name
  and UPI ID under it. Decided, not built yet.
- **Logos and the line "Scan & Pay with any UPI app" go on printed labels,** in blank fields of the case. No logo is in this repository.
- **Real payment data is hosted in India,** backups included. A server elsewhere is for the sandbox only.
- **The README says "Prototype. Not certified, not for sale".**

**Why:** none of these rules changes a part of the circuit, so waiting would gain nothing. Labels can be replaced when a rule or a gateway
changes; lettering in the plastic cannot.

**Given up:** a pilot cannot start on the day the first board works.

## UP-040 · Case: a wedge of two printed parts, speaker firing down

*25 December 2026 · recommended while the case was designed · owner may change it*

Adds to UP-002 and UP-010. The full table of choices is in [`case/README.md`](../case/README.md).

| Choice | Why |
|---|---|
| Face tilted by 20 degrees | Shopkeeper and customer share one screen. Spilt tea runs off, and the deep speaker fits below |
| Every key on its own island with drip channels around it | The switches are sealed except at their pins |
| Speaker fires down through slots, case on 7.6 mm feet | Neither a wall nor the counter closes it, and nothing can fall in |
| PETG, not PLA | The air inside reaches about 63 °C in a shop at 45 °C (computed). PLA softens at about 60 °C |
| Two printed parts, a window cut from sheet, screws into metal inserts | Few parts, and the base can be opened many times |
| No silicone anywhere inside | Its vapour stops switch contacts (UP-032) |
| Key legends engraved by laser and filled with paint | Fingers do not wear them off |

**Not finished:** 2 of 103 checks fail, for one reason: a USB plug with an angled body does not go in fully. A straight plug fits, but has no
good strain relief yet. The proposed change is in the case's README.

**Given up:** the terminal is large, about 98 × 198 × 93 mm, and needs nearly the whole bed of a common printer.

**Not proven:** nothing has been printed. Radio range, sound, heat and the fit of the keys need a printed case.

## UP-041 · Makers' datasheets are listed, not published, until the owner decides

*25 December 2026 · set while the library was built · owner decision pending*

The datasheet library has 47 documents. This repository is public, and the files belong to their makers. So git holds the list
with source, revision and checksum ([`manifest.md`](../hardware/main-board/datasheets/manifest.md)), and git ignores the files themselves.

- `hardware/main-board/datasheets/fetch.py` downloads them again and compares each checksum.
- It gets 38 of the 47. The other 9 (Analog Devices, Aratas, Molex) refuse scripts and must be opened in a browser. The manifest has the links.

**Given up for now:** the rule that every datasheet lies in the repository. If a maker removes a file, only copies on the owner's own computers remain.

**To decide:** publish them here, keep them in a private repository, or leave it like this.
