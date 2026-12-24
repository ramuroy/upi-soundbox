# Paper review: digital, display, audio, keypad and manufacturing

- **Date:** 25 December 2026
- **Reviewed:** `docs/research/hardware-components.md` (sections 1 to 4, 7, 8), `docs/decisions.md` UP-009 to UP-017,
  `docs/architecture.md` sections 6 and 7.
- **Not reviewed here:** the power chain (USB-C CC resistors, eFuse, buck, supervisor, power budget). Another review
  covers it. Where a finding here touches the power chain, it says so.
- **Status of the design:** paper only. No schematic, no board. Nothing in this review was measured.
- **Result:** 2 blockers, 6 major findings, 20 minor findings, 11 notes. The pin map changes (section 3).

The numbers in this review come from `review-calcs.py`. Its saved output is `review-calcs-output.txt`.

## 1. Documents used

All but one were downloaded again on 25 Dec 2026 from the makers' sites and compared by SHA-256 with the copies in
`hardware/main-board/datasheets/`. Every one matched. The exception is B3W-P (see below the tables). Page numbers
are PDF page numbers of the repo copy.

| Short name | File in `hardware/main-board/datasheets/` | Revision |
|---|---|---|
| Module DS | `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` | v1.8 |
| Chip DS | `espressif-ESP32-S3-v2.2.pdf` | v2.2 |
| HDG | `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf` | master, built 14 Dec 2026 |
| NHD | `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` | Rev 11, 23 Nov 2026 |
| NHD-TG | `newhaven-NHD-2.8-240320AF-CSXP-F_TransitionGuide-2025-07-16.pdf` | 16 Jul 2025 |
| ST7789VI | `sitronix-ST7789VI-V1.6.pdf` | V1.6 |
| MAX | `adi-MAX98357A-MAX98357B-rev16.pdf` | Rev 16, 2/26 |
| PUI | `pui-AS06608PS-R-revD.pdf` | rev D |
| B3W | `aratas-omron-B3W-A075-E1-08.pdf` | A075-E1-08 |
| B3W-P | `aratas-omron-tactile-switch-safety-precautions-A205-E1-07.pdf` | A205-E1-07 |
| Molex SD | `molex-54132-4062-SD-54132-064-revG.pdf` | rev G |
| Molex PS | `molex-54132-PS-54132-061-revD.pdf` | rev D |
| TPD | `ti-TPDxE05U06-SLVSBO7O.pdf` | Rev O |
| AOS | `aos-AO3400A-rev3.1.pdf` | Rev 3.1 |

Read from the web today and not in the repo:

| What | URL | Used for |
|---|---|---|
| PUI, "How Power Ratings and Distance Shape Speaker Performance" | https://puiaudio.com/news/how-power-ratings-and-distance-shape-speaker-performance | PUI's own meaning of "rated" and "max" input power |
| PUI, "Maximizing Speaker Performance: Power and Drive Circuit Considerations" | https://puiaudio.com/news/maximizing-speaker-performance-power-and-drive-circuit-considerations | DC counts towards the power rating |
| PUI white paper "Speaker Power & Distance" (uses the AS06608PS-R as its example) | https://www.puiaudio.com/wp-content/uploads/2022/08/SpeakerPowerDistance.pdf | Overdrive damage mechanism |
| ESP-IDF v6.1.1, USB Serial/JTAG console | https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/usb-serial-jtag-console.html | Download mode without buttons |
| ESP-IDF v6.1.1, Security overview, Flash Encryption, Secure Boot v2 | https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/security/ | Download mode after the security features are on |
| esptool, boot mode selection (ESP32-S3) | https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html | Manual bootloader entry |

Not obtained by my own download:

- **B3W-P** (Aratas A205-E1-07). aratas.com answered HTTP 403 every time for this file. The repo copy was read
  instead (SHA-256 begins `52d5ce79`). It was not checked against a second download.
- **PUI's product page for the AS06608PS-R.** It refuses scripted requests. The drawing itself downloaded and
  matched. The speaker's lifecycle status is therefore not confirmed (section 6).

analog.com, molex.com and aratas.com refused the first scripted requests for the other files and answered a later
one with browser-style headers.

## 2. Findings

Severity: **BLOCKER** = will not work or can be damaged. **MAJOR** = breaks a datasheet limit or leaves a real risk
unproven. **MINOR** = should be fixed, low risk. **NOTE** = for the record or for the firmware.

### 2.1 Blockers

#### B1. CC sense wired straight to GPIO1/GPIO2 breaks Espressif's ADC start-up rule with every 3 A charger

*Overlaps the power review (CC circuit). Raised here because it is a pin-map rule.*

**Evidence.**

- HDG section 1.3.11 (PDF p. 21): "When using the ADC function, ensure that the voltage on the ADC GPIOs stays at or
  below 1.4 V or above 2.0 V for the first 5 ms after the CHIP_PU voltage rises to 0.75 × VDD during every chip
  startup. If this voltage requirement cannot be met, add a power control circuit ..." Section 1.3.3 (PDF p. 12) adds
  that the timing of ADC GPIOs "may affect chip startup".
- The report (5.2) puts the CC voltage on GPIO1 and GPIO2 with no parts between. Its own table gives the CC voltage
  for a 3 A source as 1.31 to 2.04 V. Nominal is 330 µA × 5.1 kΩ = 1.68 V. That is inside the forbidden band.
- The CC voltage is there before VBUS, so it is there at every start-up. A 3 A source is what the report recommends.

| Source | CC voltage | Against the rule |
|---|---|---|
| Default (500 mA) | 0.25 to 0.61 V | allowed |
| 1.5 A | 0.70 to 1.16 V | allowed |
| 3 A | 1.31 to 2.04 V | **inside 1.4 to 2.0 V** |

**Second problem with the same wire (unproven, not from a datasheet).** A USB-C charger applies its CC pull-up before
it turns VBUS on. The module is then unpowered. The Module DS allows a pin only up to VDD + 0.3 V (Table 6-3, p. 27),
which implies a clamp from the pin to the 3.3 V rail. With the rail at 0 V that clamp would hold CC near 0.3 to
0.7 V. A 3 A charger reads anything below 0.80 V as a cable, not a sink, and would never turn VBUS on. Espressif
publishes no figure for this, so paper cannot close it. The fix below removes it.

**Fix.** Keep Rd = 5.1 kΩ 1 % on each CC pin. Add, per CC pin: 100 kΩ 1 % from CC to the GPIO, 100 kΩ 1 % from the
GPIO to ground, 100 nF from the GPIO to ground. (HDG p. 21 asks for a 0.1 µF capacitor on ADC pins anyway.)
Cost: 6 parts.

| Check | Value | Limit |
|---|---|---|
| Highest voltage on the GPIO at start-up | 1.03 V | ≤ 1.4 V |
| Tap voltage, default / 1.5 A / 3 A | 0.124–0.308 / 0.346–0.586 / 0.648–1.030 V | ADC ATTEN1 range 0–1.1 V |
| Thresholds in firmware (centred in the gaps) | 0.327 V and 0.617 V | |
| Smallest margin from a threshold to a band | 19 mV | ADC error ±6 mV (Chip DS Table 5-6, p. 66) + 2.5 mV leakage |
| Effective Rd seen by the charger | 4.97 kΩ (−2.5 %); 4.85 kΩ (−4.9 %) if the pin clamps the tap to 0 V | 5.1 kΩ ±10 % |
| Current into an unpowered pin | ≤ 20 µA | |

The ADC accuracy figure is for 25 °C with Wi-Fi off (Chip DS p. 66). Firmware should average several samples and
re-check the reading, not decide on one.

A split Rd (2 × 2.55 kΩ with the GPIO on the mid-point) needs two parts fewer. It was rejected: it still relies on
the unknown pin clamp when the module is unpowered.

#### B2. The speaker does not survive the amplifier fault. UP-010 and UP-015 rest on a wrong reading of "5 W max"

**Evidence.**

- PUI drawing rev D (p. 1): "Rated input power 4 W", "Max input power 5 W", "Impedance 8 ±15 % Ω". No test signal,
  no duration, no DC resistance.
- PUI's own definition (first PUI page in section 1): "A speaker's rated input power signifies the continuous power
  level it can handle, while the maximum input power denotes the peak power it can sustain instantaneously." And:
  "When using continuous pure tones, avoid surpassing the rated input power."
- PUI (second page): "any DC offset voltage or current must be continuously dissipated in the speaker", and steady DC
  power counts towards the power rating.
- So the limit for a fault that lasts is **4 W**, not 5 W. And with DC the cone does not move, so the coil has no air
  flow. PUI gives no DC figure at all.
- MAX p. 16: "Removing LRCLK while BCLK is present can cause unexpected output behavior including a large DC output
  voltage." A firmware bug that plays full-scale garbage gives the same power as DC.

**The 4.45 W figure is also too low.** It uses 5.5 V. The eFuse clamp allows 5.7 V. And a speaker's DC resistance is
below its rated impedance (commonly 0.8 to 0.9 of it; this ratio is an assumption, PUI states none).

| Rail | Coil resistance used | Fault power | Fault current |
|---|---|---|---|
| 5.5 V | 6.8 Ω (the report) | 4.45 W | 0.81 A |
| 5.7 V | 6.8 Ω | 4.78 W | 0.84 A |
| 5.7 V | 6.12 Ω (0.9 × 6.8) | 5.31 W | 0.93 A |
| 5.7 V | 5.44 Ω (0.8 × 6.8) | **5.97 W** | **1.05 A** |
| 5.0 V | 6.8 Ω | 3.68 W | 0.74 A |
| 5.0 V | 5.44 Ω | 4.60 W | 0.92 A |

- Even the report's own 4.45 W is above the 4 W continuous rating.
- The eFuse does not help: 1.05 A is below its 1.85 A minimum limit.
- The amplifier stays inside its ±1.6 A absolute maximum (MAX p. 4).
- **The "below 1.5 A in every case" claim (report 5.6) fails too.** The report's fault line is 0.90 A. With 5.7 V
  and a 5.44 Ω coil the same formula gives 1.16 A, and the fault total becomes 1.66 A (1.54 A for pure DC). A 1.5 A
  charger is then overloaded. That table belongs to the power review; it should be told.

**Fix (chosen for fewest parts and no tuning): one 2.2 Ω resistor in series with the speaker.**

| Series resistor | Speaker power in the worst fault | Share of 4 W rated | Resistor power in the fault | Loudness cost at 8 Ω |
|---|---|---|---|---|
| none | 5.97 W | 149 % | – | 0 dB |
| 1.5 Ω | 3.67 W | 92 % | 1.01 W | −1.5 dB |
| **2.2 Ω** | **3.03 W** | **76 %** | **1.22 W** | **−2.1 dB** |
| 2.7 Ω | 2.67 W | 67 % | 1.32 W | −2.5 dB |

- Part: 2.2 Ω, 1 %, rated at least 2 W at 70 °C (2512 pulse-proof thick film, or two 1.1 Ω 1 W in series). Give it
  copper to shed 1.2 W.
- Fault current falls to 0.75 A. The fault total by the report's formula becomes 1.32 A, back under 1.5 A.
- Loudness: the report's 90.5 dBA at 1 m (typ) becomes about 88.4 dBA.
- What stays unproven: 3 W of pure DC into a stalled coil. PUI gives no DC rating. Ask PUI for the DC resistance and
  whether 3 W DC is acceptable. If PUI states the DC resistance, the resistor can be re-sized.

Options looked at and not chosen:

| Option | Why not |
|---|---|
| Series capacitor (AC coupling) | Blocks DC only. A full-scale square wave or garbage audio still gives 5 to 6 W. Needs about 220 µF non-polar, an electrolytic that wears out in heat. |
| Gain 6 dB (GAIN_SLOT to VDD) | Caps any digital signal at 2.7 W. Does nothing for the LRCLK-loss DC fault, which is not a digital signal. |
| PTC resettable fuse | Trip current varies about 2:1 with temperature. Fault current is only about twice the loud-speech peak. Cannot be proven on guaranteed values. |
| Amplifier on 3.3 V | Puts a 1 A fault load on the Wi-Fi rail. |
| A speaker rated ≥ 6 W continuous with a stated DC resistance | Valid alternative. Needs a new part search, a bigger case. |

### 2.2 Major findings

#### M1. The 3.3 V rail can reach 3.43 V. Two parts say 3.30 V is the limit

*The regulator belongs to the power review. The limits come from the digital side.*

| Limit | Source |
|---|---|
| "If writing to eFuses, the voltage on VDD3P3_CPU should not exceed 3.3 V as the circuits responsible for burning eFuses are sensitive to higher voltages." | Chip DS Table 5-2 note 3, p. 64 |
| Panel logic supply IOVDD: 1.65 V min, 3.3 V max | NHD p. 7 |
| Rail: 3.18 to 3.43 V | The report, 5.4 (TPS62162, −3.5 % / +4 %) |

- **eFuse writes happen on this rail, and not only at the bench.** Architecture 6.5 burns `K_dev`, Secure Boot and
  flash-encryption fuses. Architecture 6.6 uses an anti-rollback counter in eFuse, which ESP-IDF burns in the field
  after an update (this ESP-IDF behaviour is from its design, not re-read today).
- **Panel.** The controller's own datasheet allows VDDI up to 3.6 V (ST7789VI p. 38). The panel maker's table says
  3.3 V. Newhaven's wiring diagram ties VDD and VDDI together (NHD p. 6) and VDD may be 3.6 V, so the table is
  probably a nominal value written as a maximum. That is a guess until Newhaven confirms it.
- **VDDI cannot be run lower to get out of this.** The panel's inputs may not go above VDDI + 0.5 V (ST7789VI
  p. 37). With VDDI at 1.8 V, a 3.3 V MCU output would be 0.24 to 1.13 V over that. VDDI must be the MCU's rail.
- With VDDI = VDD the logic levels are fine at any rail voltage: ESP32 VOH ≥ 0.8 VDD against panel VIH ≥ 0.7 VDDI
  (margin 0.32 V at 3.18 V); VOL ≤ 0.1 VDD against VIL ≤ 0.3 VDDI.

**Fix.** The rail must stay inside **3.034 V < rail ≤ 3.300 V** (3.034 V is the supervisor's highest release point,
report 5.5).

| Regulator total tolerance | Nominal set-point that fits |
|---|---|
| ±4 % | 3.160 to 3.173 V |
| ±3 % | 3.128 to 3.204 V |
| ±2 % | 3.096 to 3.235 V |

- A fixed 3.3 V regulator cannot meet it. An adjustable one set near 3.17 V can. The part choice is for the power
  review.
- If the rail stays at 3.3 V nominal, two things are needed in writing: Newhaven's statement that IOVDD may equal VDD
  up to 3.6 V, and a decision to accept eFuse writes above Espressif's stated limit. The second cannot be closed on
  paper.

#### M2. The panel connector is not defined: pin order, the SPI pin names and the tie-offs are missing

The report says only "IM0 = 0, IM1 = 1, IM2 = 1" and lists five SPI signals. A schematic drawn from that is likely
wrong in three ways.

**(a) Pin numbers reverse between the panel and the connector in the plain arrangement.**

- NHD drawing (p. 4): the contacts are on the panel's **back** face. In the back view, pin 40 is on the left and pin 1
  on the right. So from the front, tail down, pin 1 is on the **left** and the contacts face away from the viewer.
- Molex SD sheet 1: bottom contact. In the top view, with the FPC opening facing the viewer, circuit 1 is on the
  **left**.
- Panel face up beside the connector, tail straight into it: the opening faces the panel, so the connector is turned
  180° and its circuit 1 is on the **right**. Panel pin 1 lands on connector circuit 40.
- For that arrangement: **panel pin n = connector circuit 41 − n**. Any fold changes this again, and changes which
  contact side is needed.
- Fix: draw the panel, the tail and the connector to scale before the symbol is made. Name the symbol's pins by the
  connector's circuit numbers and put the panel's signal on each. Record the drawing in this folder's parent.

**(b) Pin names in SPI mode (NHD p. 5 and p. 6).**

| Panel pin | Name printed | In 4-wire SPI it is | Connect to |
|---|---|---|---|
| 1, 39 | GND | Ground | GND |
| 2–5 | NC | Not connected (touch pins on the -FT variant) | Leave open |
| 6 | SDO | Serial data out | GPIO41 (new, see m5) |
| 7 | VDD | 3.3 V supply | 3V3, 0.1 µF at the connector |
| 8 | VDDI | Logic supply | 3V3 (same net as pin 7), 0.1 µF |
| 9 | SDA | Serial data in | GPIO11 (MOSI) |
| 10 | CSX | Chip select, active low | GPIO10, 10 kΩ pull-up (m4) |
| 11 | DCX | **SCL, the serial clock** | GPIO12 (SCLK) |
| 12 | WRX | **D/C, data/command select** | GPIO13 |
| 13 | RDX | Unused | GND |
| 14–29 | DB0–DB15 | Unused | GND, all 16 |
| 30 | /RES | Reset, active low | GPIO14, 10 kΩ pull-up (m4) |
| 31 | IM0 | 0 | GND |
| 32, 33 | IM1, IM2 | 1 | **VDDI (3V3)** through one shared 470 Ω (M3) |
| 34–37 | LED-K1 to K4 | Cathodes | 130 Ω each to the MOSFET drain |
| 38 | LED-A | Anode | 5V0 |
| 40 | TE | Tearing-effect output | GPIO42 (new, see m5) |

- Pin 11 is printed "DCX" but is the clock. Pin 12 is printed "WRX" but is D/C. Swapping them gives a dead display.
- The controller says unused inputs must be fixed to VDDI or ground (ST7789VI p. 34–35). Newhaven's SPI diagram ties
  RDX, DB0–DB15 and IM0 to ground (NHD p. 6). None may float.
- **Trap in Newhaven's diagram:** it draws IM1, IM2 and LED-A on one supply symbol. On this board LED-A is 5 V. IM1
  and IM2 are logic inputs limited to VDDI + 0.5 V. They go to 3V3, never to LED-A.
- The panel has 10 kΩ pull-downs on IM1 and IM2 (NHD-TG p. 2). Each strap draws 0.33 mA.

**(c)** See M3 for the panel revision.

#### M3. An old-revision panel (Rev1A) has no SPI and shorts the 3.3 V rail on this board

- NHD revision history (p. 3): SPI was added in part revision **Rev1B** (document Rev 7, Dec 2024).
- NHD-TG p. 1: on Rev1A, pin 9 is NC, pin 32 is NC and **pin 33 is GND**. On Rev1B, pin 33 is IM2.
- This board ties pin 33 to 3V3. A Rev1A panel puts a dead short on the rail through the tail. It also cannot work
  in SPI at all.
- The order code is the same for both. The report records distributor stock with an 18-week lead time, so old stock
  is possible.

**Fix.**

1. Purchase order and incoming check: "Rev1B only". The label on the back reads `NHD-2.8-240320AF-CSXP-F_Rev1B`
   (NHD p. 4).
2. Strap IM1 and IM2 to 3V3 through one shared 470 Ω resistor. The level stays at 0.91 × VDDI (needs ≥ 0.7). A wrong
   panel then draws 7 mA instead of shorting the rail. Cost: 1 part.

#### M4. GPIO0 has no pull-up of its own

- The report leaves GPIO0 on a bare test pad, held high only by the chip's internal pull-up.
- HDG p. 18: "It is recommended to place a pull-up resistor at the GPIO0 pin."
- The internal pull-up is 45 kΩ **typ**, with no minimum or maximum (Module DS Table 6-3, p. 27). The report itself
  refuses to rely on it for the keypad.
- If GPIO0 reads low at any reset, the chip waits in download mode and the product is dead until the next power
  cycle. If download mode has been disabled by eFuse, it cannot boot at all in that state. A damp or dirty pad near a
  keypad that sees spills is a realistic leak to ground.
- Resets happen at every power cut and every watchdog recovery.

**Fix.** 10 kΩ from GPIO0 to 3V3, placed at the module. No capacitor on GPIO0 (HDG p. 18). Keep the test pad.

#### M5. ESD arrays with nothing between them and the GPIOs do not protect the GPIOs

- TPD p. 7: breakdown 6.5 V min, 8.5 V max. Clamp voltage 10 V at 1 A and 14 V at 5 A, both **typ**. Dynamic
  resistance 0.8 Ω typ. At the 16 to 30 A of an 8 kV contact discharge that is about 23 to 34 V (calculated from the
  typical figures; no maximum is given).
- The ESP32 pin is good for VDD + 0.3 V in operation and 2 kV human-body model (Module DS p. 27, p. 47).
- The pin's own protection starts to conduct near 4 V, before the array reaches breakdown. With no series part the
  pin takes the current first. This is why UP-011's arrays, as drawn, do not close the risk they were added for.

**Fix.**

| Lines | Add | Residual pin current at a 23 V clamp |
|---|---|---|
| 8 keypad lines | 47 Ω in series, between the array and the GPIO (two 4 × 47 Ω arrays, one part number) | about 0.4 A for tens of ns, against 1.33 A for the pin's 2 kV rating |
| USB D+ and D− | 22 Ω in series, between the array and the module | about 0.85 A |
| CC1, CC2 | Already behind 100 kΩ (B1) | negligible |

- HDG p. 22 already asks for series resistors (22 or 33 Ω) on the USB lines.
- The column pull-ups stay on the switch side of the 47 Ω, so the contact current does not change.
- Row low level with 47 Ω, four keys pressed in one row: 0.38 V, against a 0.86 V input-low limit. With 100 Ω it
  would be 0.58 V; 47 Ω keeps more margin.
- The switches' ground terminals go to the ground plane by the shortest path. They take the discharge first.

#### M6. The B3W switch on a multilayer board with no prototype: allowed only under conditions

Omron's precautions sheet says things the report does not.

| Omron statement | Page | Effect here |
|---|---|---|
| "The Switch is designed for a 1.6-mm thick, single-side PCB." Double-sided through-hole boards "may result in loose mounting, improper insertion, or poor heat resistance in soldering ... it is recommended that a verification test is conducted before use." | B3W-P p. 1 | The board will be 1.6 mm but plated-through and multilayer |
| "Before soldering the Switch on a multilayer PCB, test to confirm that soldering can be performed properly. Otherwise the Switch may be deformed by the soldering heat" | B3W-P p. 1 | A process check is required |
| "Do not solder the Switch more than twice", 5 minutes apart | B3W-P p. 1 | One rework per switch at most |
| Wave: 260 °C max, 5 s max, pre-heat 100 °C max. Hand: 350 °C max, 3 s max | B3W-P p. 1–2 | No reflow profile exists for the B3W |
| Silicone near the switch "may stop the contacts from functioning properly" | B3W-P p. 1 | No silicone conformal coat, sealant or silicone-insulated wire in the case |
| "Do not use Sealed Switches while submersed in water or in locations exposed to water." Water drops for a long time may enter. | B3W-P p. 1–2 | IP67 does not mean spill-proof in service |
| Operating humidity 35 to 85 % (at 5 to 35 °C); −25 to +70 °C at 60 % RH max, no condensation | B3W p. 2 | An Indian monsoon is outside the humidity range |
| IP67 "excluding the terminal section" | B3W p. 1 | The solder side is not sealed |
| Clean only with alcohol-based solvent, not water | B3W-P p. 2 | Use no-clean flux; no aqueous wash after the switches are fitted |

**Verdict: the B3W-4150 can stay, under these conditions.**

1. Board 1.6 mm thick. Holes to the datasheet: five of 1.2 ±0.05 mm finished, two of 1.8 ±0.05 mm for the bosses
   (B3W p. 5). The boss holes are not plated.
2. Thermal-relief spokes on every switch pad that meets a plane or a wide trace. The ground terminal (terminal 5)
   especially.
3. The switches are soldered after the reflow parts, by hand or selective solder inside Omron's limits. They never
   go through the reflow oven.
4. The first assembled board is checked: every switch seats flat, clicks, and reads under 1 Ω. This is the "verification
   test" Omron asks for. It checks the soldering process, not the circuit, so it does not need a circuit prototype.
   The owner should confirm this reading of the no-prototype rule.
5. No silicone anywhere inside the case. If a conformal coat is used (UP-016 leaves it open), it is acrylic or
   urethane and is masked off the switches.
6. The case keeps liquid off the switches (UP-016). The IP67 figure is not a licence to let them stand wet.
7. The humidity limit is accepted as a risk, or the owner asks Aratas for a statement above 85 % RH.

A sealed switch with a maker's reflow profile exists in the same Omron family (B3S and B3SN, B3W-P p. 2). Their
datasheets were not read for this review. They are 6 mm surface-mount parts and do not take the B32 key tops, so they
would change the keypad mechanics. Not recommended unless the conditions above cannot be met.

**Terminal arrangement (B3W p. 5), for the footprint:** terminals 1 and 2 are joined inside, terminals 3 and 4 are
joined inside, the switch closes the 1-2 pair to the 3-4 pair, and terminal 5 is the cover (ground).

### 2.3 Minor findings

| # | Finding | Evidence | Fix |
|---|---|---|---|
| m1 | The report says the backlight has four LEDs, and that Vf is given at 40 mA per LED. It has **eight** LEDs: two in parallel on each cathode pin, 20 mA each at 160 mA. | NHD drawing p. 4, "Backlight driver circuit diagram" | Correct the text. The 130 Ω per cathode design stands (section 4.1). |
| m2 | The report's backlight figures are from Rev 10. Rev 11 says 160 mA in the pin table too, 160 mA is typical, 100 mA is "still acceptable", and there is still no stated maximum. | NHD p. 5, p. 7; NHD-TG p. 2 | Keep 130 Ω. See section 4.1 for other values. |
| m3 | The MOSFET gate is driven straight from GPIO38. The edge is about 0.35 µs, switching up to 100 mA through the tail. | AOS p. 2: Qg 7 nC max | Add 470 Ω in series with the gate, with the 100 kΩ pull-down on the gate side. Edges about 0.8 µs. PWM at 20 kHz or more (section 4.1). |
| m4 | The panel's CSX, /RES, clock, data and D/C float while the MCU is in reset (130–270 ms at every power-up, and every watchdog reset). The controller wants no floating inputs. | HDG Table 9, p. 19: GPIO10–14 have no pull at reset. ST7789VI p. 34–35. | 10 kΩ pull-up on CSX and 10 kΩ pull-up on /RES. The panel then ignores the bus and keeps its picture during an MCU reset. Firmware always sends a hardware reset at start (ST7789VI p. 136, note 4). |
| m5 | SDO and TE are not connected. Without read-back the firmware cannot tell a missing or dead panel from a good one. | NHD p. 5; ST7789VI p. 34 | Route SDO to GPIO41 and TE to GPIO42. No parts. Reads are limited to 6.67 MHz by the panel, so any GPIO will do. |
| m6 | No series resistor on the SPI clock. | HDG section 1.3.8, p. 17 | 33 Ω in series at the module on SCLK. |
| m7 | The FPC is slightly outside what Molex asks for. Width 20.5 ±0.10 against ±0.07. Exposed contact length 3.50 ±0.30 against 3.5 min. Pad width ±0.05 against +0.04/−0.03. | NHD p. 4; Molex SD sheet 3 | Accept: Newhaven names this connector for this panel (NHD p. 5). The contact point is 1.9 mm from the tail's end, so 3.2 mm of pad is enough. |
| m8 | The connector's actuator is rated for 20 open/close cycles. | Molex PS p. 3 | Write it in the assembly notes. A panel is fitted once, with few re-seats. |
| m9 | The tail carries parts up to 1.5 mm high and a conductive shield on both faces. | NHD p. 4 | Keep bare copper, vias without mask and test pads out from under the tail. Leave the height free. |
| m10 | The speaker's inductance is not stated. The amplifier needs more than 10 µH. | MAX p. 33; PUI p. 1 | Ask PUI for the inductance and DC resistance (same question as B2). A 66 mm voice coil is far above 10 µH in practice; that is not a guarantee. |
| m11 | In an adapter over-voltage fault the amplifier runs at up to 5.7 V. Its guaranteed range ends at 5.5 V; absolute maximum 6 V. | MAX p. 4 | For the power review. No damage expected; operation is not guaranteed in that fault. |
| m12 | The speaker's size in the report is wrong. Drawing: frame 66.3 mm square, 29 mm deep, mounting holes on a 75.5 mm diagonal. Report: 66.8 × 66.8 × 26.5 mm. | PUI p. 1 | Use the drawing for the case. |
| m13 | A two-key press on one column shorts two row drivers if idle rows are driven high: about 36 mA through the contacts (rated 50 mA max). | Section 4.3 | Firmware: rows are open-drain, idle rows high-impedance. The 47 Ω resistors of M5 cut the fault to about 18 mA if firmware gets it wrong. |
| m14 | No diodes: three keys held at the corners of a rectangle show a fourth, phantom key. On this product that would be a wrong digit in an amount. | Matrix property | Firmware: accept a new key only while no more than two keys are down. Two keys can never make a phantom. No diodes needed. |
| m15 | CHIP_PU is driven push-pull by the supervisor and nothing can pull it low. A test fixture cannot reset the board, and esptool's classic auto-reset cannot work. | Report 7.2 | 1 kΩ between the supervisor output and CHIP_PU, test pad on the CHIP_PU side. (Supervisor choice is the power review's; this is the access requirement.) |
| m16 | A blank module needs GPIO0 held low to be flashed over USB the first time. The report implies no strap is ever needed. | HDG section 1.5, p. 38: "If the flash is empty, set the chip or module to Joint Download Boot mode" | The GPIO0 pad must be reachable by the production fixture. See m17. |
| m17 | Programming and test access is nine loose pads. | Report 7.5 | Add a Tag-Connect TC2030-NL footprint (no part): 3V3, GND, CHIP_PU, GPIO0, U0TXD, U0RXD. Keep labelled pads too (section 5). |
| m18 | The module must see **one** reflow, peak 235–250 °C, and is MSL 3 (168 h after the bag is opened). | Module DS p. 47 | All reflow parts on one side of the board, or the module's side reflowed last. Tell the assembler: peak 240–245 °C (the connector allows 245 ±5 °C, Molex PS p. 8). |
| m19 | TI now ships the USON-10 in two outlines. The newer one (DQA0010B) has exposed metal between pins 3 and 8, both ground. | TPD p. 28–33 | Use the DQA0010A pad pattern and keep everything except ground out from under the body between pads 3 and 8. |
| m20 | No fiducials, tooling holes or panel rules are named. The board has 0.5 mm-pitch parts. | Report 7.6 | Three global fiducials, local fiducials at the FPC connector, the module and the TQFN. Check PCB Power's assembly limits before layout (still unverified). |

### 2.4 Notes

| # | Note |
|---|---|
| n1 | **USB-OTG download mode drives three pins.** In that ROM mode GPIO38 is driven low, GPIO39 low and GPIO40 high (HDG Table 12, p. 22). On this board that means backlight off, amplifier off, and a keypad column held high. All harmless. Burning `EFUSE_DIS_USB_OTG_DOWNLOAD_MODE` at provisioning removes it (HDG p. 22). |
| n2 | **Strapping pins 3, 45, 46.** Leave all three with no trace and no pad. GPIO3 floats and is ignored unless `EFUSE_STRAP_JTAG_SEL` is burnt (Module DS Table 4-5, p. 16): never burn it. GPIO45 and GPIO46 rely on internal pull-downs that are typ-only; with no copper attached that is acceptable. Burning `EFUSE_VDD_SPI_FORCE` and `EFUSE_VDD_SPI_TIEH` makes GPIO45 irrelevant (Module DS Table 4-4, p. 15). |
| n3 | **USB Serial/JTAG stops in light sleep and deep sleep** (ESP-IDF USB Serial/JTAG console page). Firmware must not use automatic light sleep on development units, or flashing needs the GPIO0 pad. |
| n4 | **Amplifier firmware rules.** LRCLK must start within half an LRCLK period of BCLK (MAX p. 18); the ESP32 I2S master starts both together. Never stop or re-route I2S while SD_MODE is high: pull SD_MODE low first. Only 8, 16, 32, 44.1, 48, 88.2, 96 kHz are supported (MAX p. 16). At 16 kHz use BCLK = 512 kHz or 1.024 MHz, never 256 kHz (MAX p. 18). Audio goes in the left slot. Wait 7.5 ms after enabling (MAX p. 4). |
| n5 | **Backlight life.** 20 000 h minimum to half brightness at 160 mA and 25 °C (NHD p. 7). That is 4.6 years at 12 h a day, 2.3 years always on, shorter when hot. Firmware should dim the screen when idle. |
| n6 | **Backlight PWM and QR scanning.** A slow PWM makes dark bands in a phone camera's picture of the QR code. Use 20 kHz or more, which is also above hearing. |
| n7 | **Factory reset and field download.** Neither needs a part. Factory reset: a two-key chord held at power-up, read early by the firmware. Field download mode needs the case opened to reach GPIO0, and is useless once release security is on (section 4.4). |
| n8 | **USB-C data pins.** The receptacle has D+ and D− on both rows. Join A6 to B6 and A7 to B7 at the connector, or flashing works in one plug orientation only. (Power review's connector; noted because it affects flashing.) |
| n9 | **Temperature limits of the fitted parts.** Speaker −20 to +50 °C (PUI). Panel −20 to +70 °C "absolute max" (NHD p. 7). Switch −25 to +70 °C. Connector −20 to +85 °C (Molex PS p. 1). Module −40 to +85 °C. The speaker sets the product's limit at 50 °C. |
| n10 | **The owner's "hold the last state" rule.** I read it as a rule for lighting outputs and did not apply it to this backlight or amplifier. Here both go off whenever the MCU resets, by design. With m4's pull-ups the picture itself survives an MCU reset; the backlight blinks off for about a second. If the owner wants the backlight held through a reset, that needs a latch and is a new decision. |
| n11 | **Certification, unverified.** Espressif's RF test firmware loads over UART only (HDG p. 39), so the UART pads, GPIO0 and CHIP_PU access are needed at a test lab. Whether this product falls under BIS compulsory registration as a point-of-sale terminal was not checked. A safety assessment would look at exactly the B2 fault and at the 3D-printed case's flammability. |

## 3. Corrected pin map

Pins that change are in bold. No existing assignment moves; two signals are added and several get parts.

| Function | GPIO | Module pin | External parts | Checked against |
|---|---|---|---|---|
| USB D− / D+ | 19 / 20 | 13 / 14 | **22 Ω series each (M5)**, ESD array at the connector | Fixed pins. D+ has the USB pull-up at reset (HDG Table 9). Glitches at power-up are normal for these pins (HDG Table 10). |
| CC1 / CC2 sense | 1 / 2 (ADC1_CH0 / CH1) | 39 / 38 | **100 kΩ / 100 kΩ divider + 100 nF each (B1)** | ADC1 works with Wi-Fi on; only ADC2 does not (Chip DS p. 59). |
| LCD SCLK | 12 (FSPICLK) | 20 | **33 Ω series (m6)** | IO_MUX pin of the FSPI bus (Module DS Table 3-1, p. 11) |
| LCD MOSI | 11 (FSPID) | 19 | – | IO_MUX pin |
| LCD CS | 10 (FSPICS0) | 18 | **10 kΩ pull-up (m4)** | IO_MUX pin |
| LCD D/C | 13 | 21 | – | Plain GPIO use |
| LCD RESET | 14 | 22 | **10 kΩ pull-up (m4)** | The 60 µs low glitch at power-up is a valid reset pulse (≥ 10 µs, ST7789VI p. 48). Harmless. |
| **LCD SDO (new)** | **41** | 34 | – | Input. No glitch listed. Input in every ROM mode (HDG Table 12). |
| **LCD TE (new)** | **42** | 35 | – | Input. Same. |
| Backlight gate | 38 | 31 | **470 Ω series (m3)**, 100 kΩ pull-down | No glitch, no pull at reset (HDG Tables 9, 10) |
| I2S BCLK, LRCLK, DOUT | 4, 5, 6 | 4, 5, 6 | – | 60 µs low glitch at power-up; amplifier is in shutdown then |
| Amp SD_MODE | 39 | 32 | 2.2 kΩ series | No glitch, no pull at reset |
| Keypad rows (open-drain outputs) | 7, 8, 9, 15 | 7, 12, 17, 8 | **47 Ω series each (M5)**, ESD array | Low glitch at power-up looks like a scan. Harmless. |
| Keypad columns (inputs) | 16, 17, 21, 40 | 9, 10, 23, 33 | 2.7 kΩ pull-ups on the switch side, **47 Ω series each (M5)**, ESD array | GPIO40 is driven high in USB-OTG download mode (n1). Harmless on a pulled-up column. |
| UART0 TX / RX | 43 / 44 | 37 / 36 | Pads beside the module pins | RX has a pull-up at reset (HDG Table 9) |
| GPIO0 (boot strap) | 0 | 27 | **10 kΩ pull-up (M4)**, test pad | |
| GPIO3, GPIO45, GPIO46 | 3, 45, 46 | 15, 26, 16 | **No trace, no pad (n2)** | |
| CHIP_PU | EN | 3 | Supervisor through **1 kΩ (m15)**, test pad | Must not float (Module DS p. 11) |

Spare after this: 18, 35, 36, 37, 47, 48. Keep 35 to 37 free: they are lost if the N16R8 fallback module is ever
used (Module DS p. 12, note b).

**Parts added by this review: 18** (each resistor array counted as one part).

| Finding | Parts |
|---|---|
| B1 | 4 × 100 kΩ, 2 × 100 nF |
| B2 | 1 × 2.2 Ω 2 W |
| M3 | 1 × 470 Ω |
| M4 | 1 × 10 kΩ |
| M5 | 2 × (4 × 47 Ω) array, 2 × 22 Ω |
| m3 | 1 × 470 Ω |
| m4 | 2 × 10 kΩ |
| m6 | 1 × 33 Ω |
| m15 | 1 × 1 kΩ |

## 4. Detail behind the findings

### 4.1 Backlight

- **Arrangement (NHD p. 4).** One anode pin. Four cathode pins. Two LEDs in parallel on each cathode pin. 160 mA
  total is 40 mA per cathode pin and 20 mA per LED.
- **The two LEDs on one pin share current without their own resistors.** That is inside the panel and cannot be
  changed. If one LED of a pair fails open, the other takes the whole pin current.
- **No maximum current is stated** (NHD p. 7). The only figures are 160 mA typical, with lifetime given at 160 mA,
  and "100 mA still acceptable" (NHD-TG p. 2). The footnote on p. 7 refers to a "MAX level stated" that the table
  does not state.

Total current for each resistor value, at the 5.7 V clamp ceiling:

| R per cathode | Vf 2.8 V (datasheet min) | Vf 2.6 V (the report's guess) | Vf 2.4 V | Vf 2.0 V (floor) | Nominal (5.0 V, 3.1 V) | One LED of a pair open, Vf 2.4 V |
|---|---|---|---|---|---|---|
| **130 Ω** | 89 mA | 95 mA | 102 mA | 114 mA | 58 mA, about 365 cd/m² typ | 25 mA in one LED (127 % of 20 mA) |
| 110 Ω | 105 mA | 113 mA | 120 mA | 135 mA | 69 mA, about 430 cd/m² | 30 mA |
| 91 Ω | 128 mA | 136 mA | 145 mA | 163 mA | 84 mA, about 520 cd/m² | 36 mA (181 %) |
| 68 Ω | 171 mA | 182 mA | 194 mA | 218 mA | 112 mA, about 700 cd/m² | 49 mA |

- **The "2.6 V unverified" assumption does not matter at 130 Ω.** Even at an impossible Vf of 2.0 V the total is
  114 mA, 71 % of the 160 mA operating point. The question the report left open is closed.
- **Keep 130 Ω.** It stays near the 100 mA figure, inside the power budget's 123 mA line, and limits a lone LED to
  127 % of its share. 68 Ω, which the report offers as an upgrade, goes over 160 mA at the top of the rail and must
  not be used. 91 Ω is the most that stays under 160 mA at Vf 2.4 V, and it breaks the 123 mA budget line.
- **Brightness is not regulated.** It follows the rail: 18 mA (about 115 cd/m²) at 4.0 V with Vf 3.4 V, 58 mA at
  nominal, 102 mA at 5.7 V. Readable throughout; the report already accepts this.
- Resistor load: 84 mW worst case in a 250 mW 1206.
- Connector pin current: 102 mA on pin 38, rating 0.5 A per contact (Molex PS p. 1).
- **Gate drive.** VOH with no load is ≥ 0.8 × VDD = 2.30 V at the lowest rail (Module DS Table 6-3). Espressif gives
  VOH for a high-impedance load only; a MOSFET gate is one. RDS(on) ≤ 48 mΩ is specified at 2.5 V; at 2.30 V the
  part is above its 1.45 V maximum threshold but outside the tested point. At 0.1 A the dissipation is under 1 mW
  either way. Off state: 100 nA gate leakage × 100 kΩ = 10 mV, against a 0.65 V minimum threshold.
- **PWM.** With 470 Ω the edge is about 0.8 µs: 1.6 % of a 20 kHz period, about 9 mW of switching loss.

### 4.2 Audio

| Check | Result | Source |
|---|---|---|
| SD_MODE high level through 2.2 kΩ, worst case (rail at the supervisor trip 2.87 V, 92 kΩ pull-down, resistor +5 %) | 2.24 V. Left channel needs more than 1.5 V. Margin 0.74 V. | MAX p. 7, p. 17 |
| SD_MODE with the MCU in reset | 50 nA leakage × 108 kΩ = 5 mV. Shutdown needs less than 80 mV. | MAX p. 7; Module DS p. 27 |
| Board leakage that would defeat shutdown | 0.74 µA into the pin, that is anything under about 7.7 MΩ to the 5 V rail | Calculated. Keep SD_MODE away from 5 V copper; guard it with ground. |
| SD_MODE abs max (VDD + 0.3 V) when 3.3 V outlives 5 V | 2.2 kΩ limits it to 1.4 mA; the pin allows 20 mA | MAX p. 4, p. 17 |
| Gain, GAIN_SLOT to ground | 11.4 to 12.6 dB | MAX p. 5 |
| 16 kHz sample rate | Supported (15.2 to 16.8 kHz) | MAX p. 6 |
| BCLK with no MCLK | 32, 48 or 64 × LRCLK: 512 kHz or 1.024 MHz. Range 243.2 kHz to 25.8 MHz. | MAX p. 6 |
| Logic levels | VIH 1.3 V min, VIL 0.6 V max: fine from 3.3 V logic | MAX p. 6–7 |
| Exposed pad | Not connected inside. Solder to the ground plane for heat. | MAX p. 15 |
| Supply bypass | 0.1 µF and 10 µF at the pin | MAX p. 33 |
| Output filter | None needed up to 30 cm of cable per the maker's plot; the plot is a typical result, not a limit | MAX p. 28 |

- The "amplifier is off whenever the MCU resets" claim is **correct**.
- It does not cover the dangerous fault. LRCLK loss, or garbage audio, happens with the MCU running and SD_MODE high.
  Only B2's resistor covers that.
- No ferrite beads are proposed. The maker's own measurement is with 30 cm of cable and no filter, the lead here is
  under 15 cm, and the owner's rule is no speculative parts. Keep the two output traces short, together and away
  from the antenna. If the EMC test fails later, beads go in the speaker lead, not on the board.

### 4.3 Keypad

| Check | Result |
|---|---|
| Contact current, rail 3.18 to 3.43 V, 2.7 kΩ 1 % | 1.17 to 1.28 mA. Inside the 1 to 50 mA rating (B3W p. 2). |
| Contact current if the rail is lowered to 3.03–3.30 V (M1) | 1.11 to 1.24 mA. Still above 1 mA. |
| Row driver current, four keys in one row | 5.1 mA. Espressif gives 28 mA sink as typ only (Module DS p. 27); the ratio is about 5. |
| Bounce | 5 ms max (B3W p. 2). Sample every 5 ms and require three equal samples. |
| Ghosting | Firmware lock-out (m14). |
| Row-to-row short | Open-drain rows (m13). |
| Operating life | 3 000 000 operations min at 1.96 N (B3W p. 2) |

- "10 µA at 1 VDC" is a reference value, not a rating (B3W p. 2). The report is right to design for 1 mA.
- After releasing a row, wait at least 10 µs before reading the next one; the 2.7 kΩ pull-up needs under 1 µs.

### 4.4 Flashing and recovery with no buttons

What Espressif's documents say, state by state:

| State of the device | Can it be flashed over USB? | What is needed | Source |
|---|---|---|---|
| Blank module (factory) | Yes | GPIO0 held low at power-up | HDG p. 38, step 1 |
| Development firmware running normally | Yes, automatically | Nothing | ESP-IDF USB Serial/JTAG console: "able to put the ESP32-S3 into download mode automatically" |
| Firmware has re-used the USB pins, disabled the controller, crashed in a tight loop, or sleeps | Not automatically | GPIO0 low, then a power cycle (there is no reset button) | Same page: "manually put the ESP32-S3 into download mode by pulling low GPIO0 and resetting the chip". HDG p. 39 lists the same cases. |
| After flashing with GPIO0 held low | – | Release GPIO0 and power-cycle to run | HDG p. 38, steps 4–5 |
| Secure Boot or flash encryption on | Only "basic flash write". No code can be loaded to RAM, no flash read. esptool needs `--no-stub`. | – | ESP-IDF Security overview, "UART Download Mode" |
| Flash encryption in release mode | A flashed image is written unencrypted and will not boot. "For subsequent plaintext field updates, use OTA scheme." A local re-flash works only if the flash key was generated on the PC and kept. | – | ESP-IDF Flash Encryption |
| Download mode permanently disabled (Espressif's recommended production setting) | No | – | Same |
| ROM USB-OTG stack (DFU) | Disabled once Secure Boot or flash encryption is on | Not used by this design | ESP-IDF Secure Boot v2, "Restrictions" |

- Espressif calls the restricted mode "Secure **UART** Download mode". The pages read do not say in so many words
  that it also covers the USB Serial/JTAG port. Keep the UART0 pads as the guaranteed route.
- HDG p. 39: "It is recommended that the user retains control of the strapping pins" and "It is recommended to
  retain the UART download interface". The design meets both once M4, m15 and m17 are done.
- **A release unit with both firmware slots bad, or with no working Wi-Fi, cannot be recovered locally.** That is a
  consequence of the security design in architecture section 7, and the report says so. It is an accepted product
  decision, not a hardware fault. It puts weight on the rollback logic in architecture 6.6.
- The report's sentence "do not short CHIP_PU to GND" stays true unless m15's resistor is fitted.

## 5. Test points

The owner's rule asks for a labelled test point on every rail, ground, reset/enable, boot strap, flashing port and
each bus. The report has nine. This board needs these.

| Group | Points | Count |
|---|---|---|
| Rails | VBUS, 5V0, 3V3 | 3 |
| Ground | One near each of: USB connector, module, amplifier, FPC connector | 4 |
| Reset and boot | CHIP_PU, GPIO0 | 2 |
| Flashing, UART | U0TXD, U0RXD | 2 |
| Flashing, USB | D+, D− (small in-line pads on the module side of the 22 Ω) | 2 |
| USB-C | CC1, CC2 at the connector; CC1 tap, CC2 tap at the GPIOs | 4 |
| Display SPI | SCLK, MOSI, CS, D/C, RESET, SDO, TE | 7 |
| Backlight | Gate, MOSFET drain | 2 |
| I2S and amplifier | BCLK, LRCLK, DIN, SD_MODE | 4 |
| Speaker | OUTP, OUTN: the JST header pins serve | 0 |
| Keypad | 4 rows, 4 columns: the switch pins serve. Add pads on the GPIO side of the 47 Ω resistors. | 8 |
| Power-chain signals | For the power review to list | – |
| **Total** | | **38** |

Plus the Tag-Connect footprint (m17), which repeats 3V3, GND, CHIP_PU, GPIO0, U0TXD and U0RXD for a fixture.
No test point on GPIO3, GPIO45 or GPIO46 (n2).

## 6. Manufacturing

| Part | Package | Hand-solderable? | Note |
|---|---|---|---|
| ESP32-S3-WROOM-1-N16 | Module, edge castellations plus a ground pad underneath | Edge pads yes. The ground pad is optional (Module DS p. 41). | One reflow only, 235–250 °C peak, MSL 3 |
| TPS259531DSGR, TPS62162DSGR | WSON-8, 2 × 2 mm, exposed pad | No | Reflow |
| TPD4E05U06DQAR × 3 | USON-10, 2.5 × 1 mm, 0.5 mm pitch | No | Reflow. Two outlines (m19). |
| MAX98357AETE+T | TQFN-16, 3 × 3 mm, exposed pad | No | Reflow, 260 °C max (MAX p. 4) |
| Molex 54132-4062 | Gull-wing leads, 0.5 mm pitch | With skill | Reflow, 245 ±5 °C peak (Molex PS p. 8) |
| USB4105-GF-A | Surface-mount signal pins, through-hole shell stakes | Stakes yes; signal pins are partly under the shell | Not in this review's scope |
| TLV809EA29DBZR, AO3400A | SOT-23 | Yes | |
| B3W-4150 × 16, JST B2B-XH-A | Through-hole | Yes | After reflow. Omron's limits in M6. |

- Any assembler with a stencil and a reflow oven can place these packages. PCB Power's own service is still
  unverified.
- The owner's hand-solder rule for in-house prototypes was not applied: this board is to be fab-assembled.

**Lifecycle, as found on 25 Dec 2026.**

| Part | Status | How it was checked |
|---|---|---|
| ESP32-S3-WROOM-1-N16 | In production | No NRND or EOL mark in Module DS v1.8 |
| NHD-2.8-240320AF-CSXP-F | On sale; part revision changed to Rev1B in Dec 2024 (M3) | NHD revision history; datasheet manifest |
| MAX98357AETE+T | In production | Datasheet Rev 16 dated Feb 2026 lists it (MAX p. 34); ADI's product page not readable by script |
| AS06608PS-R | **Not confirmed** | PUI's product page refuses scripted requests. Drawing dated 2020. Ask PUI together with B2. |
| B3W-4150, B32 tops | In production (Aratas) | Datasheet manifest |
| Molex 54132-4062 | Active | Datasheet manifest |
| AO3400A, TPD4E05U06DQAR, TLV809EA29DBZR | Active | Datasheet manifest; TI package addenda |

## 7. Checked and found correct

| Claim in the report | Verdict | Source |
|---|---|---|
| GPIO35, 36, 37 are free on the N16 | Correct. Only octal-PSRAM modules use them. | Module DS p. 12, note b |
| N16 is rated −40 to 85 °C; R8 variants 65 °C | Correct | Module DS Table 1-1, p. 3 |
| GPIO12 and GPIO14 have a 60 µs low glitch at power-up; harmless for the display | Correct. So have GPIO1 to 14, 15, 16 and 17. | HDG Table 10, p. 20 |
| GPIO38 and GPIO39 have no glitch and no pull at reset | Correct | HDG Tables 9, 10, p. 19–20 |
| GPIO18 has a high-level glitch | Correct ("low-level/high-level") | HDG Table 10 |
| GPIO1 / GPIO2 are ADC1_CH0 / CH1; ADC1 works with Wi-Fi | Correct | HDG Table 11, p. 21; Chip DS p. 59 |
| ADC error ±10 mV in ATTEN2, at 25 °C with Wi-Fi off | Correct, including the conditions | Chip DS p. 66 |
| GPIO19 / GPIO20 are USB D− / D+ | Correct | Module DS p. 11 |
| GPIO45 must be low for a 3.3 V flash; internal pull-down | Correct | Module DS p. 13, p. 15 |
| UART0 on GPIO43 / GPIO44 | Correct | Module DS p. 12 |
| SCLK 12, MOSI 11, CS 10 | Correct, and they are the IO_MUX pins of the FSPI bus, so the GPIO matrix sets no speed limit. The panel allows 62.5 MHz writes. | Module DS p. 11; NHD p. 10 |
| No MISO needed | Correct for operation. Read-back is still worth a wire (m5). | ST7789VI p. 34 |
| Internal pull-ups are 45 kΩ typ only | Correct | Module DS p. 27 |
| Keypad row current is within the GPIO's drive | Correct: 5.1 mA against 28 mA typ. No guaranteed figure exists. | Module DS p. 27 |
| Supervisor in place of the RC on EN | Correct in principle: needs 50 µs, gets 130 ms or more | HDG Table 2, p. 11 |
| Antenna: at the board edge, 15 mm clear in the housing | Correct | HDG p. 33 |
| Module decoupling 22 µF + 0.1 µF | Meets Espressif's 10 µF + 0.1 µF | HDG p. 8–11 |
| 4-wire SPI is IM0 = 0, IM1 = 1, IM2 = 1 | Correct | NHD p. 5; ST7789VI p. 33 |
| Panel: no touch on this variant | Correct. Pins 2–5 are NC. The family's touch variants end in -FT and -FCTP (NHD-TG p. 2). The meaning of each letter in "AF-CSXP" is not in the spec and was not verified. | NHD p. 5 |
| Panel reset timing | 10 µs low minimum; wait 5 ms after release (120 ms if it was awake). Firmware matter. | NHD p. 11 |
| Panel supply sequencing | Any order. No damage if power is cut without warning. | ST7789VI p. 136–137 |
| Molex 54132-4062 is bottom contact for 0.30 mm FPC; the tail is 0.30 ±0.03 mm | Correct | Molex SD sheets 1, 3; NHD p. 4 |
| Panel contacts are on the back face | Correct | NHD p. 4 |
| AO3400A: threshold 0.65–1.45 V, 48 mΩ max at 2.5 V, 30 V | Correct | AOS p. 2 |
| MAX98357A figures in the report's table | All correct in Rev 16 | MAX p. 4–7 |
| SD_MODE through 2.2 kΩ selects the left channel; reset gives shutdown | Correct with margin (section 4.2) | MAX p. 7, p. 17 |
| An 8 Ω speaker keeps the amplifier under ±1.6 A; 4 Ω would not | Correct: 1.05 A worst case here | MAX p. 4 |
| B3W-4150: 1–50 mA, 5 ms bounce, 3 000 000 operations, ground terminal | Correct | B3W p. 1–2 |
| B32-1310 fits the B3W-4150 | Correct per the datasheet manifest; not re-derived here | Manifest row 19 |

## 8. What this review did not do

- It did not check the power chain.
- It did not check the GCT USB connector or the JST connector.
- It did not read the datasheets of alternative parts (Omron B3S, other speakers).
- The speaker's DC resistance, inductance and lifecycle are open with PUI.
- Whether Newhaven allows IOVDD above 3.3 V is open with Newhaven.
- The FPC pin mapping in M2(a) is derived from two drawings read by eye. It must be drawn to scale and checked again
  before the symbol is made.
- ESD figures in M5 are built from typical clamp values. They show the direction of the fix, not a guaranteed level.
