# Schematic review: signals, parts around the module, connectors

25 Dec 2026. Independent review, on paper. The reviewer did not draw the schematic.

## Verdict

**Yes, this half may go to layout after one fix: SD-M1.** It moves one wire to another module pin. No part is added.

| Blocker | Major | Minor | Note |
|---|---|---|---|
| 0 | 1 | 2 | 8 |

- **Covered:** module pins, display and its connector, backlight, audio, keypad, USB data and ESD, test points, and the
  footprints of these parts.
- **Not covered:** power input, eFuse, buck, supervisor. Another review covers them.
- **State reviewed:** commit `68bbb1e`, netlist `schematic/output/soundbox-main.net`, SHA-256 `3eee9155…40298a`.
  The firmware was read as it stood on 25 Dec 2026; part of it was not committed yet.
- Page numbers are PDF pages of the files in `../../datasheets/`. **TYP** marks a figure the maker does not guarantee.

## 1. Findings

### SD-M1 (major): the amplifier is switched on, not off, while the module resets

**What is wrong.** Net `AMP_SD` is on U1 pin 32, GPIO39. That pin is also the JTAG clock, MTCK. After reset the chip
turns on its internal pull-up there. The pull-up beats the amplifier's own 100 kΩ pull-down. So SD_MODE goes high, which
means "on, left channel".

The design says the opposite in three places:

| Place | Claim |
|---|---|
| `design/architecture.md` section 2.6 | The chip's 100 kΩ pull-down keeps the amplifier off in reset |
| `design/architecture.md` section 3, pin 32 | "input, no pull" |
| Schematic sheet 6, note 3 | "the amplifier stays off while the module resets" |

**Evidence.**

- `espressif-ESP32-S3-v2.2.pdf` p.17, table 2-1, MTCK: after reset "IE" with note 7. Note 7 on p.18: "Depends on the
  value of EFUSE_DIS_PAD_JTAG: 0 - WPU is enabled, 1 - pin floating". A new chip has 0.
- The hardware design guide prints the same table on p.19 **without** note 7. That is probably how it was missed.
- Pull-up: 45 kΩ TYP, no limits given (module datasheet p.27).
- Amplifier (`adi-MAX98357A-MAX98357B-rev16.pdf` p.7): pull-down 92 to 108 kΩ. Off is only sure below 0.08 V. Left
  channel is sure above 1.5 V.

| Calculation | Result |
|---|---|
| SD_MODE in reset, 3.135 V, 92 kΩ, R8 5.1 kΩ, pull-up 45 kΩ TYP | 3.135 × 92 / (92 + 5.3 + 45) = **2.03 V** |
| The same at 3.239 V, 108 kΩ | **2.22 V** |
| Pull-up that still gives 1.5 V on the weakest rail | any value under about 95 kΩ |
| Pull-up that would leave the amplifier off for sure | over about 4.3 MΩ |

**When it happens.** After every reset: power-up, watchdog, crash, restart, and all the time in UART or USB-serial
download mode. It ends when `sb_speaker_mute_pin()` runs, the first line of `app_main` (`firmware/main/main.c` line 20).
The boot ROM and the bootloader run before that.

**What it can do.** BCLK, LRCLK and DIN float in that time. With BCLK still, the amplifier stays in standby and is
silent (p.16). If a floating BCLK picks up edges, that is "BCLK without LRCLK". The maker warns there of "a large DC
output voltage" (p.16). Expect clicks or noise in the shop, and in the worst case DC in the speaker for the length of the
boot. The design record puts the speaker's worst fault at 6.0 W against its 8 W rating, so damage is not expected.

**Release units.** The release build turns on Secure Boot. ESP-IDF v6.1.1 then burns this eFuse at the first start
(`secure_boot_secure_features.c` line 41), and after that the pin floats and the amplifier is off. So the fault shows on
the first board, on every development unit, and on each release unit until its first start is done. That is luck, not
design: nothing in the record asks for it.

**Fix: move `AMP_SD` to a pin that has no pull.**

1. Schematic, module sheet: move net `AMP_SD` from U1 pin 32 (IO39) to **U1 pin 24 (IO47)**. Leave pin 32 open.
   R8, TP32 and U5 stay as they are.
2. `firmware/platform/sb_board/include/sb_board.h` line 51: `SB_PIN_AMP_SD_MODE 47`. Correct the list of spare pins
   on line 75.
3. Correct the three claims above, and the pin table row for pins 24 and 32.

Why IO47 is safe:

| Check | Result | Source |
|---|---|---|
| State at and after reset | Input, no pull | Chip datasheet p.17, SPICLK_P |
| Power-up glitch | None listed | Chip datasheet p.18–19, table 2-2 |
| USB-OTG download mode | Not driven | Design guide p.22, table 12 |
| Boot strap | No | Module datasheet p.13 |
| Level | 3.3 V on the N16 module (1.8 V only on R16V) | Module datasheet p.41 |
| SD_MODE in reset | 50 nA × 108 kΩ = 5 mV, limit 80 mV | Module datasheet p.27 |

IO48 (pin 25) is equal. Do not use IO18: it has a high glitch at power-up. Do not solve it with a resistor: it would
have to be under about 1.2 kΩ. Burning the eFuse on every board also works, but only after the first start, and it cannot
be undone.

### SD-m1 (minor): chip-select timing to the display is a little short at 40 MHz

- **Limit:** chip select must be low 15 ns before the first clock edge and stay low 15 ns after the last write edge
  (`newhaven-…-rev11.pdf` p.10; `sitronix-ST7789VI-V1.6.pdf` p.44, TCSS and TCSH).
- **Now:** `firmware/platform/sb_screen/sb_panel.c` lines 155–163 set no `cs_ena_pretrans` or `cs_ena_posttrans`.
  In SPI mode 0 that leaves about half a clock: 12.5 ns at 40 MHz. The half clock is my reading of the mode 0 waveform,
  not a figure from Espressif.
- **Change:** add `.cs_ena_pretrans = 1, .cs_ena_posttrans = 1`. That gives about 37 ns. The driver allows it because
  the device is half-duplex. Firmware only; it does not hold up the layout.

### SD-m2 (minor): solder control under the module

The author asked about this. **The one large square is electrically right. Its solder mask is not good.**

- **Maker** (module datasheet p.45): nine 0.9 mm squares, 3.7 mm overall, 0.5 mm gaps, vias in the gaps.
- **Footprint** `ESP32-S3-WROOM-1`: one 3.9 mm square, all of it free of mask, nine 0.9 mm paste windows in the right
  places, and twelve open vias with 0.2 mm holes.
- **Risk:** solder spreads over the open copper and runs down the vias. The amount under the module is then unknown.
  Espressif warns that the wrong amount lifts the module off its edge pads (p.41).
- **Change, in the project's copy of the footprint:**
  1. Keep the solid copper square. It is better for heat and ground.
  2. Open the mask only in nine 0.9 mm windows, the same as the paste.
  3. Cover the vias with mask on both sides.
  4. Make the holes 0.3 mm if the fabricator charges for 0.2 mm.

### Notes

| ID | Note | Suggested change |
|---|---|---|
| SD-n1 | **R35 and R36 do not do what the record says.** Section 2.5 says the panel "keeps its picture while the MCU resets". The backlight is off then (R7), and `sb_panel.c` lines 179–182 reset the panel at every start. Nobody sees that picture | Either remove both (two parts less, no function lost), or keep them for defined levels and correct the reason |
| SD-n2 | **Rule F8 and the code differ.** F8: ignore new keys while more than two are down. `sb_keypad.c` lines 112–134: refuse a key only if it could be a phantom. The code is safe | Change the text of F8 |
| SD-n3 | **KOA does publish land patterns.** See section 2.3. KiCad's pads are usable | Add KOA's Appendix B to the datasheet library and its manifest |
| SD-n4 | **J3 holes.** JST gives 1.0 ±0.05 mm for two circuits and advises larger holes in glass-fibre board (`jst-XH-catalog…` p.2, note 4). The footprint has 1.0 mm | Order 1.0 mm as the finished size after plating; 1.05 mm is better |
| SD-n5 | **Display tail.** A gentle S-bend is fine. One fold turns the contacts away and reverses the order. Tail width is 20.5 ±0.10 mm, Molex asks ±0.07; Newhaven names this connector for this panel | Fix the display height and the bend in the case drawing before J2 is placed |
| SD-n6 | **The antenna rule area is 48 × 21 mm, on all layers.** It is in the footprint. It is board area if the module does not sit at an edge | Place the module first, antenna over the board edge |
| SD-n7 | **TE is wired but the firmware does not use it.** No part, no harm. Tearing on screen can be cured later in firmware | None |
| SD-n8 | **No 499 Ω in U0TXD.** Espressif advises it (design guide p.17). Here the net is a pad beside the module | None. Keep the pad within a few millimetres of pin 37 |

## 2. The three points the author could not settle

### 2.1 Q1 AO3400A pin numbers: settled, correct

`aos-AO3400A-rev3.1.pdf` p.1 shows the top view with the leads named. With the drain up, the gate is lower left and the
source lower right.

| Pad | Place in the footprint, drain to the right | Lead | Net |
|---|---|---|---|
| 1 | Upper left | Gate | BL_GATE |
| 2 | Lower left | Source | GND |
| 3 | Right | Drain | BL_DRAIN |

Turn the maker's picture a quarter turn clockwise: the drain points right, the gate is upper left, the source lower left.
That is the footprint. The missing numbers do not matter, because position decides.

### 2.2 Module ground pad: settled

See SD-m2. One square is fine for the circuit. The mask should follow the maker's nine squares.

### 2.3 KOA land patterns: settled, KiCad's pads are usable

KOA Speer, "Appendix B, pad dimensions", <https://www.koaspeer.com/pdfs/Appendix_B.pdf>, read 25 Dec 2026, SHA-256
`995f224014c6beecd5ccc580e5cb73bfa85d036a37f32bd3bba2b217f16196db`. Reflow table, millimetres:

| Size | Pattern | Gap | Overall | Width | Pad length |
|---|---|---|---|---|---|
| 0603 | KOA, RK73 (1J) | 1.0 | 2.0 | 0.6 | 0.5 |
| | KOA, RK73 AT (1J) | 1.0 | 2.5 | 0.85 | 0.75 |
| | KiCad `R_0603_1608Metric` | 0.85 | 2.45 | 0.95 | 0.80 |
| 1206 | KOA, RK73 and SG73 (2B) | 2.2 | 4.0 | 1.4 | 0.9 |
| | KOA, RK73 AT (2B) | 2.05 | 4.4 | 1.7 | 1.175 |
| | KiCad `R_1206_3216Metric` | 1.8 | 4.05 | 1.75 | 1.125 |

KiCad's pads cover KOA's standard pads completely and are close to its larger AT pads. KOA says the best size may differ
with the process. No change is needed. I found no Susumu pattern in the library; those parts have the same 1.6 × 0.8 mm
body.

## 3. Checked and found right

### 3.1 Module U1

All 41 pins were compared with the module datasheet p.10–13, and the firmware header with the netlist, by a Python
script. No difference apart from SD-M1, which is about reset state and not about numbers.

| Check | My result | Limit or source |
|---|---|---|
| GPIO0 | 5.1 kΩ up, no capacitor, pad TP9 | Design guide p.18 |
| GPIO3, 45, 46 | Open, no copper | Module datasheet p.13–16 |
| GPIO35–37 | Open | Lost with octal-PSRAM modules, p.12 |
| CC sense | GPIO1, GPIO2 = ADC1 channels 0, 1 | Works with Wi-Fi on |
| CC pin voltage, 500 mA source | at most 243 mV with a current source, 277 mV with a resistor | Firmware decides at 328 + 15 mV |
| CC pin voltage, 1.5 A source | at least 405 mV | The same |
| ADC range | 0 to 1.1 V against at most 1.02 V | `sb_source.c`; chip datasheet p.66 |
| USB | IO19 = D−, IO20 = D+. A6 with B6, A7 with B7 | Not swapped, both plug directions |
| 60 µs low glitch at power-up | On GPIO1–17. Harmless on each net | Chip datasheet p.18–19 |
| Backlight in reset | GPIO38 has no pull, R7 holds the gate low | Chip datasheet p.17 |
| USB-OTG download mode | GPIO38, 39 low, GPIO40 high: harmless | Design guide p.22 |
| Flashing a blank module | BOOT low at power-up, then USB or UART | Design guide p.38. TP3, 5, 8, 9, 10, 11 give every signal |

### 3.2 Display DS1 and connector J2

I derived the order from the two drawings before looking at the author's drawing.

1. Newhaven p.4, back view: the contacts are visible, pin 40 is left, pin 1 is right. The side view marks the back as the
   contact side. From the front, tail down, pin 1 is therefore left.
2. Panel face up: the contacts face the board. The 54132-4062 touches from below. They meet.
3. Molex p.1: with the solder tails up and the opening down, circuit 1 is left. The tail comes from the opposite side, so
   the connector is turned 180° and circuit 1 is right.
4. So **circuit = 41 − panel pin**. All 40 circuits of the netlist agree.

| Check | My result | Limit |
|---|---|---|
| Mode | IM0 = 0, IM1 = IM2 = 1: 4-wire SPI with separate data out | Newhaven p.5; ST7789VI p.33 |
| Clock and data/command | On panel pins 11 and 12 | Printed DCX and WRX; right in this mode |
| Unused inputs | RDX, DB0–DB15 at ground | Newhaven p.6 |
| IM1, IM2 level through R37 | 0.83 × VDDI, 0.79 if the panel's pull-downs are 20 % low | ≥ 0.7 × VDDI |
| Logic supply | 3.239 V at most | 3.3 V |
| Write clock | 25 ns period, 12.5 ns high and low | ≥ 16 ns, ≥ 7 ns |
| Read clock | 250 ns | ≥ 150 ns |
| Reset | 2 ms low, then 125 ms | ≥ 10 µs, ≥ 120 ms |
| Contact point | 1.7 mm from the end of the tail | Contacts are 3.5 ±0.3 mm long |
| Pixel format command | 0x55, 16 bits | ST7789VI p.224. The other setup values are Newhaven's |

### 3.3 Backlight

| Check | My result | Limit |
|---|---|---|
| Nominal, 5.0 V, LED 3.1 V | 58 mA | – |
| Top of the rail, 5.878 V, LED 2.8 V | 98 mA | 160 mA TYP operating point; no maximum published |
| The same, LED 2.0 V (pessimistic) | 124 mA, agrees with the record | The same |
| Heat in each 130 Ω resistor | 0.12 W | 0.25 W |
| Gate high level | ≥ 2.48 V | Threshold ≤ 1.45 V |
| Before the first picture | Off | `sb_screen.c` |

### 3.4 Audio U5

| Check | My result | Limit |
|---|---|---|
| All 16 pins and the exposed pad | Right | p.15 |
| SD_MODE when driven high | ≥ 2.37 V | > 1.5 V for the left channel, p.7 |
| Gain | 11.4 to 12.6 dB, GAIN_SLOT at ground | p.5 |
| Format | Philips I2S, 16 bit, 16 kHz | "A" version; 15.2 to 16.8 kHz, p.6 |
| BCLK | 512 kHz, 32 × LRCLK | ≥ 243.2 kHz, p.6 |
| Start | Clocks with zeros first, then SD_MODE, then at least 8 ms | ≤ 7.5 ms, p.4 |
| Stop | Silence through all buffers, then SD_MODE low, clocks keep running | p.16 |
| Loudest peak | 7.68 V × 58 % = 4.45 V | 1.46 W in 6.8 Ω, rule F7: 1.5 W |

### 3.5 Keypad

| Check | My result | Limit |
|---|---|---|
| Contact current | 1.21 to 1.49 mA | 1 to 50 mA, B3W p.2 |
| Low level, one key | ≤ 0.39 V | ≤ 0.78 V |
| Low level, four keys in one row | ≤ 0.57 V | ≤ 0.78 V |
| Column rise time | about 0.2 µs | Row is driven about 1 ms before reading, 10 µs at the least |
| Bounce | Four equal samples, more than 6 ms | 5 ms, B3W p.2 |
| Two keys in one column | Rows are open drain, no short | `sb_keys.c` line 32 |
| Phantom keys | Refused by the code | `sb_keypad.c` lines 112–134 |
| Terminals | 1-2 row, 3-4 column, 5 ground | B3W p.5 |
| Key map | 16 of 16 agree with `sb_keypad.c` | Script |
| Key tops | B32-13x0 is made for the B3W-4000 series; B3W-4150 is its projected type with ground terminal | B32 p.1, p.3 |

The low levels use 0.1 × VDD at the driver. Espressif gives that figure for a light load; 6 mA is light against the
28 mA TYP rating, but it is not guaranteed.

### 3.6 ESD arrays

U6 stands between J1 and R19, R20. U7 and U8 stand between the switches and the 49.9 Ω resistors. Both orders are right.
Channels are on pads 1, 2, 4, 5, ground on 3 and 8. The opposite pads have no chip connection. Stand-off is 5.5 V.

### 3.7 Footprints

| Footprint | Compared with | Result |
|---|---|---|
| ESP32-S3-WROOM-1 | Module datasheet p.42, p.45 | 40 edge pads exact. Ground pad: SD-m2 |
| Molex 54132-4062 | SD-54132-064 p.2 | Pads, nail pads, no-copper areas and order exact |
| MAX98357A | ADI 90-0031 rev C | Exact, pin 1 right |
| TPD4E05U06 | SLVSBO7O p.29 | Exact |
| B3W-4150 | B3W p.5, top view | Five 1.2 mm and two 1.8 mm holes exact, not mirrored |
| USB4105 | Drawing rev B4 p.1 | Pads, four slots, two holes, distance to the board edge exact. A1/B12 to A12/B1 order right |
| B2B-XH-A | Catalogue p.2, p.5 | Pitch 2.5 mm, body 7.4 × 5.75 mm right. Hole: SD-n4 |
| AO3400A | PO-00001 p.1 | Exact |
| APT1608 LED | V22A p.1 | Exact. Pad 1 is the cathode and goes to ground |
| Test pads | – | 1.0 and 1.5 mm, no solder paste |

Every outline (courtyard) of these footprints encloses its pads and body. J2's includes the open actuator.

### 3.8 Test points

40 pads. Every rail, ground, reset, boot strap in use, UART, USB, display, I2S, amplifier and keypad line has one. The
speaker lines are reached at J3. GPIO3, 45 and 46 have none on purpose; I agree.

## 4. Where I disagree with the earlier reviews

I read them only after my own checks. Of the paper review for power I read only what touches this half.

| Document | It says | I find |
|---|---|---|
| Schematic self-review, U5 pin 4 | "ok", internal pull-down | Wrong in reset: SD-M1 |
| Schematic self-review, U1 "Others" | "ok" | Wrong for pin 32: SD-M1 |
| Paper review, digital, sections 3 and 7 | GPIO39 has "no pull at reset" | It has a pull-up until an eFuse is burnt |
| Paper review, digital, section 4.2 | "The amplifier is off whenever the MCU resets" is correct | Not on this pin |
| Paper review, digital, m4 | With pull-ups the panel keeps its picture in a reset | True for the panel, no use to anyone: SD-n1 |
| Self-review, open points 1, 2, 3 | Open | Settled in section 2, Susumu's own pattern excepted |

Everything else in them that touches this half agrees with my results.

## 5. What paper cannot settle, and how to test it on the first board

| Point | Test | Good result |
|---|---|---|
| Amplifier quiet in reset (after SD-M1) | Hold TP8 low, release, watch TP32 and listen. Repeat with TP9 held low | TP32 under 0.08 V until the firmware speaks. No click |
| Picture upright and not mirrored | Show a text screen | If wrong, change MADCTL in `sb_panel.c`. Firmware only |
| Display at 40 MHz over the real tail | Full-screen pattern for an hour | No wrong pixel. Otherwise 26.7 MHz |
| Panel answers on its data output | Read the ID in the start log | Any answer except all ones or all zeros |
| Solder under the module | X-ray, or check that the module lies flat | No gap at the edge pads |
| Switch soldering on a multilayer board | Every key: flat, clicks, under 1 Ω | All 16 |
| Static discharge at keys and USB | Discharge test. Clamp voltages are TYP only | No reset, no damage |
| Wi-Fi range in the case | Signal strength at a known distance | Close to a bare module |
| Radio noise from the speaker leads | Pre-scan with the final lead length | Under the limit |

## 6. How it was checked

- The netlist was read by a Python script. Pin tables were typed in from the datasheets, not taken from the author's
  scripts.
- Drawings were compared by eye with the coordinates in the footprint files.
- No KiCad rule check was run again. The saved report shows 0 errors and 0 warnings.
- The firmware was read, not built and not run.
- Resistors were counted at ±3.6 % for low and high limits, the record's end-of-life allowance. The 3.3 V rail was taken
  as 3.135 to 3.239 V from the design record; I did not derive that range again.
- From the record, not checked again: speaker fault power of 6.0 W, stock and prices, the panel's 10 kΩ pull-downs on
  IM1 and IM2.
