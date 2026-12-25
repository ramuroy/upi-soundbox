# upi-soundbox

An open-source payment terminal for shop counters in India. The shopkeeper types in an amount, the
device shows a fresh UPI QR code for exactly that amount, and a speaker announces the payment as
soon as it is confirmed.

> **Status (25 December 2026): designed and running on a PC, nothing built yet.** The server and the
> device's firmware are written, and the firmware runs in an emulator against the real server with a
> mock payment gateway. The circuit board is drawn and routed, and the case is designed. No board or
> case has been made and no real payment has been taken. Independent reviews found faults in the
> software; most are fixed, and nobody has reviewed the fixes or the routed board yet. The current state and the
> remaining work are in [`docs/status.md`](docs/status.md).

![The terminal, a computer drawing](case/pictures/hero.png)

*Computer drawing of the designed case. Nothing has been printed yet.*

> **Prototype. Not certified, not for sale.** Nobody has tested this design for electrical safety. If you
> build one, you do it at your own risk. In India, selling or lending such a device very likely needs
> approvals first: see [`docs/research/india-compliance.md`](docs/research/india-compliance.md).

## Why build it

A printed UPI QR sticker on a shop counter has three problems:

- The customer types the amount by hand, so mistakes are easy.
- The shopkeeper has to check a phone to see whether, and by whom, a payment arrived.
- A fraudster can paste their own QR sticker over the shop's, and a customer can flash a fake
  "payment successful" screen.

This project builds the whole chain in the open: the circuit board, the firmware, the server and
the case.

## How it will work

```
 keypad ──► device (ESP32) ──HTTPS──► backend ──API──► payment gateway
              │  draws the QR            ▲  │                │
              │  on its screen           │  └─◄── webhook ◄──┘  (signature checked)
              ▼                          │
           speaker ◄── "paid" message ───┘  (authenticated)

 customer's UPI app scans the on-screen QR and pays the gateway
```

1. The shopkeeper types the amount.
2. The backend asks a licensed payment gateway for a single-use QR with that exact amount and an
   expiry time.
3. The device draws the QR on its own screen.
4. The customer pays with any UPI app.
5. The gateway notifies the backend. The backend checks the notification's signature, records the
   payment once, and sends the device an authenticated message.
6. The speaker announces the amount received.

The gateway is not final. The backend works today with a built-in mock gateway, so the whole flow
runs on one PC with no account. Cashfree's sandbox is the first real one added
([`docs/research/gateway-sandboxes.md`](docs/research/gateway-sandboxes.md)).

**Try it:** [`backend/README.md`](backend/README.md) starts the server and a simulated device, and
runs a sale from amount to announcement. [`firmware/README.md`](firmware/README.md) does the same
with the real firmware in an emulator.

## Security goals

- The payment gateway's API keys live only on the backend. The device never sees them.
- Every sale gets its own short-lived QR on a screen, so there is no sticker to cover.
- The backend accepts a gateway notification only if its signature is valid, and processes each
  payment exactly once.
- The device accepts only authenticated messages from the backend, so a forged message cannot make
  it announce a payment.
- Secure Boot and flash encryption on the ESP32, so the firmware and stored credentials can't be
  swapped, or read out by software or over USB.

## Hardware (designed, not built)

A custom KiCad board in a 3D-printed case, on Wi-Fi, powered from USB-C. Ratings come from guaranteed
datasheet limits; where a maker gives only typical figures, the design record says so. Two paper
reviews of the first design and two of the drawn schematic found faults, and this is the corrected one.

| Function | Part |
|---|---|
| MCU | ESP32-S3-WROOM-1-N16 (Secure Boot v2, flash encryption, native USB) |
| Display | Newhaven 2.8 in IPS, 240×320, SPI. Shows QR codes at 0.72 mm per module. |
| Audio | MAX98357A I2S amplifier, Visaton FRS 7 speaker (8 Ω, 8 W) |
| Keypad | 16 sealed (IP67) Omron switches |
| Power | USB-C that reads what the charger offers, TPS25974L eFuse (switches off above 5.6 to 5.9 V and above 1.55 to 1.9 A), TPS629210 buck for 3.2 V, TLV809E reset supervisor |

- [Schematic (PDF)](hardware/main-board/schematic/output/soundbox-main-schematic.pdf)
- [Design record](hardware/main-board/design/architecture.md): every net and why it is there
- [Parts list](hardware/main-board/design/parts.md) with margins and stock
- [Power budget](hardware/main-board/design/budget/budget-output.txt): 73 scripted checks
- [Board layout](hardware/main-board/layout/README.md): 90 × 178 mm, four layers, fully routed, with the files for the board maker. Not reviewed by a second person yet
- [Where to buy the parts in India](hardware/main-board/sourcing/2026-12-25/README.md), with prices and fallbacks
- [Case](case/README.md): two printed parts and a window, with STEP and STL files. One fault is open
- [Bring-up guide](hardware/main-board/bring-up/README.md): soldering, first power, tests. Not tried yet

## Roadmap

| Step | State |
|---|---|
| 1. Research and architecture | **Done** |
| 2. Backend | **Works with the mock gateway.** A Cashfree sandbox adapter is written and tested against recorded traffic, not yet against Cashfree itself. |
| 3. Circuit board: schematic checked on paper, then layout and fabrication | **Designed.** The schematic is reviewed twice, the board is routed. Next: a review of the layout, then the order. |
| 4. Firmware for the ESP32 | **Written, and running in an emulator** against the real backend. Wi-Fi, display, sound and keypad drivers are unproven until there is a board. |
| 5. Case | **First version designed**, not printed. The opening for USB plugs with an angled body has to grow. |
| 6. Live demo | Approach to be chosen (UP-012) |

## Documents

- [`docs/status.md`](docs/status.md): what is done, what is left, open questions.
- [`docs/decisions.md`](docs/decisions.md): every decision with its reasons, and which ones still
  hold.
- [`docs/architecture.md`](docs/architecture.md): how the system fits together.
- [`docs/protocol.md`](docs/protocol.md): the messages between device and backend.
- [`docs/research/payment-gateways.md`](docs/research/payment-gateways.md): Indian gateways, NPCI
  and RBI rules.
- [`docs/research/india-compliance.md`](docs/research/india-compliance.md): Indian approvals for the
  prototype, a shop pilot and a sale.
- [`docs/research/hardware-components.md`](docs/research/hardware-components.md): the first part
  choices, from October. The design record replaces them where they differ.

## Licence

Apache License 2.0. See [`LICENSE`](LICENSE).
