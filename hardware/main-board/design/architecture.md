# Main board architecture

25 Dec 2026. This is the design record for the schematic. It merges the October design, both paper reviews and the
passives note. The schematic had two independent reviews on 25 Dec 2026; their changes are in here and listed in
`review-resolution.md` section 8. UP-013 to UP-017 wait for the owner.

| File | Holds |
|---|---|
| `parts.md` | Every part, rating, margin, stock; changes from October |
| `budget/budget.py`, `budget/budget-output.txt` | 73 checks against datasheet limits. Run 25 Dec 2026, Python 3.15.3, all pass |
| `review-resolution.md` | One row per review finding |
| `owner-decisions.md` | Choices the owner may change. This file uses the recommended option in each |
| [`docs/decisions.md`](../../../docs/decisions.md) | UP-027 to UP-033 record these changes |

Page numbers are PDF pages of files in `../datasheets/`. **TYP** = not guaranteed. "Budget n" = section n of the output.

## 1. Block diagram

```
USB-C J1 ─VBUS─┬─ C11 0.1 µF ───────────┐
               ├─ R101‖R102 1.35 Ω ─ C1  │
               └──────────── U2 eFuse ───┴─ 5V0 ─┬─ U3 buck ── 3V3 ─┬─ U1 ESP32-S3 module
                 1.55–1.905 A limit              │  3.135–3.239 V   ├─ display logic (DS1)
                 off above 5.59–5.88 V           ├─ U5 amplifier ─ J3 ─ LS1 speaker
                                                 └─ LED-A of DS1    ├─ U4 supervisor ─ R39 ─ CHIP_PU
                                                                    └─ key pull-ups, D1
J1 CC1/CC2 ─ Rd 5.1 k ─ 100 k ─ GPIO1/GPIO2 (100 k + 0.1 µF to ground)
J1 D+/D− ─ U6 ESD ─ 22 Ω ─ GPIO20/GPIO19
U1 ─ SPI + SDO + TE ─ J2 (40-way FPC) ─ DS1        U1 ─ PWM ─ Q1 ─ 4 × 130 Ω ─ LED-K1..K4
U1 ─ I2S + SD_MODE ─ U5                            U1 ─ 49.9 Ω ×8 ─ U7, U8 ESD ─ SW1..SW16
```

## 2. Blocks, net by net

### 2.1 USB-C input

| Net | Connection | Why |
|---|---|---|
| VBUS | J1 A4, A9, B4, B9 → U2 IN | 5 A for the four pins together (`gct-USB4105-spec-revA3.pdf` p.2) |
| VBUS | C11 0.1 µF at U2 IN and GND | TI asks ≥ 0.1 µF there (`ti-TPS2597-SLVSGG5D.pdf` p.42) |
| VBUS_DAMP | VBUS → R101 ‖ R102 (2 × 2.7 Ω) → C1 4.7 µF → GND | Stops the cable from ringing with C1. Two resistors share the pulse: 173 W each at worst (budget 2). Not 3.3 Ω or more: VBUS would fall faster than TI's −10 V/µs on a short cable |
| CC1, CC2 | J1 A5 / B5 → R1 / R2 5.1 kΩ → GND; ESD in U6 | Tells the source a sink is present |
| CC1_SENSE, CC2_SENSE | CC → 100 kΩ (R15 / R16) → GPIO1 / GPIO2; 100 kΩ (R17 / R18) and 0.1 µF (C15 / C16) to GND | Pin ≤ 1.04 V with any source, under Espressif's 1.4 V start-up rule (budget 7) |
| USB_DP, USB_DN | J1 A6 + B6, A7 + B7 → U6 → R19 / R20 22 Ω → GPIO20 / GPIO19 | Both rows joined so either plug side works. Series resistor per Espressif (HDG p.22) |
| Shell, GND | J1 shell and A1, A12, B1, B12 → ground plane | |
| SBU | J1 A8, B8 open | USB 2.0 does not use them |

No TVS on VBUS. A live 21 V plug-in peaks at 26.1 V on a cable of 3 µH and 26.9 V at 4 µH, against 28 V (budget 2). If C1
loses more capacitance than its typical curve shows, the same cables give 26.9 V and 27.8 V. So paper does not prove this
case; section 11 has the test. Mains-surge immunity (IEC 61000-4-5) is not claimed.

### 2.2 eFuse U2, TPS25974LRPWR

| Pin | Name | Net | Value and reason |
|---|---|---|---|
| 1 | EN/UVLO | EFUSE_EN | R4 499 kΩ from VBUS, R5 200 kΩ and C17 10 nF to GND. On by 4.57 V, off between 3.52 V and 4.17 V at end of life. 6.32 V at a 21 V fault, limit 6.5 V |
| 2 | OVLO | EFUSE_OVLO | R11 43.2 kΩ, R12 11.5 kΩ, both 0.1 %; C13 4.7 nF. Off above 5.592–5.878 V |
| 3 | PG | GND | Open drain, not used |
| 4 | PGTH | GND | Not used. An analog input, so it is tied: 0 V is inside its −0.3 to 6.5 V rating (p.5) |
| 5 | IN | VBUS | |
| 6 | OUT | 5V0 | |
| 7 | DVDT | EFUSE_DVDT | C12 4.7 nF: 5 V in 4–19 ms, at most 31 mA charging current. TI wants 100 Ω in series above 10 nF (p.25) |
| 8 | GND | GND | |
| 9 | ILM | EFUSE_ILM | R3 3.32 kΩ, a value TI tests: 1.55–1.905 A |
| 10 | ITIMER | EFUSE_ITIMER | C14 10 nF: overloads shorter than 4.0 ms pass, at 12.8 ms at the latest it trips |

- **Why separate dividers for EN and OVLO.** TI wants at least 350 kΩ above EN on supplies over 5 V (p.6 note 2). At
  that impedance the 0.1 µA pin leakage would take the over-voltage margin.
- **Why C13.** The lockout releases only when the input falls below 5.09–5.36 V. Plug-in ringing lifts the pin to 1.28 V
  on a 5.25 V charger (trip is 1.183 V), so without C13 a good charger could leave the terminal off. With C13 the
  worst plug-in at 5.5 V is 1.163 V.
- **Why 4.7 nF.** The lockout acts about 47 µs late, so a charger that runs away upwards faster than 2.5 V/ms can lift 5V0
  above the amplifier's 6 V absolute maximum for that long. 10 nF allowed only 1.2 V/ms. 2.2 nF would allow 5.3 V/ms, but
  then a 5.5 V charger could lock the terminal out whenever a load stops: 1.214 V at the pin (budget 2).
- **What 4.7 nF leaves open.** At 5.25 V no load stop can trip the lockout. At exactly 5.5 V, the USB limit, the pin
  can reach 1.191 V, 8 mV over the lowest trip level. That needs a 4 µH cable, the worst tolerance of every part and
  1 A that stops at once, and it clears by a replug. Accepted: 10 nF would close it, but would halve the protection
  against a charger that runs away. Test 2 measures it.
- **Why C17.** EN stands 6.5 V at most. Without C17 it follows the ringing of a live 21 V plug-in to 8.1 V. C17 also makes
  the lockout act before EN switches on, so a wrong charger never reaches 5V0 at plug-in.
- **After a trip.** Overload, short and overheating latch the output off (p.30–31). It clears when VBUS falls under about
  1.6 V: tell the user to **unplug the cable for 5 seconds**. A weak charger that sags under a short does not latch; the
  terminal then tries again and again.
  Over-voltage does not latch, but a source that stays above 5.09 V may need a replug.

### 2.3 Buck U3, TPS629210DRLR

| Pin | Name | Net | Value and reason |
|---|---|---|---|
| 1 | FB/VSET | BUCK_FB | R13 43.2 kΩ to 3V3, R14 10.0 kΩ to GND, 0.1 % |
| 2 | PG | GND | Unused; TI allows GND or open (p.14) |
| 3 | VOS | 3V3 | To the pad of C3, away from SW |
| 4 | SW | BUCK_SW | To L1 only |
| 5 | GND | GND | |
| 6 | VIN | 5V0 | C2 10 µF at the pin |
| 7 | EN | 5V0 | At C2 |
| 8 | MODE/S-CONF | 5V0 | At C2. High = external feedback, 2.5 MHz, forced PWM, output discharge (Table 8-1) |

- Output 3V3: L1 2.2 µH, C3 22 µF, C4 22 µF at the module. The net keeps the name 3V3; it is 3.192 V nominal,
  3.135–3.239 V at DC.
- The window is 3.034 V (supervisor release) to 3.300 V (eFuse writes, panel IOVDD). Margins: 101 mV and 61 mV.
- TI publishes load-step behaviour only as scope pictures (p.35, about ±45 mV, TYP). Firmware rule F4 keeps eFuse
  writes away from radio bursts.

### 2.4 Supervisor U4 and reset

- U4 VDD = 3V3 with C10 0.1 µF. RESET → R39 1.02 kΩ → CHIP_PU (module pin 3).
- R39 lets a fixture pull CHIP_PU low: 3.3 mA from U4, limit 5 mA.
- Power LED: 3V3 → R9 1.02 kΩ → D1 → GND, 0.6–1.5 mA.
- No capacitor on CHIP_PU. U4's delay is far above the 50 µs the module needs.

### 2.5 Display and backlight

- SPI: SCLK through R21 22 Ω at the module, MOSI, CS, D/C, /RES. SDO and TE return to GPIO41 and GPIO42.
- R35 5.1 kΩ pulls CSX to 3V3, so the panel ignores noise on the bus while the MCU resets. /RES needs no pull-up: the
  backlight is off then and the firmware resets the panel at every start (F9).
- IM1 and IM2 together go to 3V3 through R37 1.02 kΩ. High level 0.83 × VDDI against 0.7. If an old Rev1A panel is fitted,
  R37 limits the short to 3.3 mA.
- LED-A = 5V0. Each cathode → 130 Ω (R61–R64) → Q1 drain. Q1 source = GND. GPIO38 → R38 1.02 kΩ → gate; R7 100 kΩ gate to
  GND, so the backlight is off in reset.
- Q1 pads: 1 gate, 2 source, 3 drain. J2's fitting nails → GND.
- Current 58 mA nominal, 124 mA at worst (budget 5). **Never 68 Ω**: it passes 160 mA at the top of the rail.

### 2.6 Audio

- U5 VDD = 5V0 with C5 10 µF and C9 0.1 µF. GAIN_SLOT = GND (12 dB). Exposed pad = GND.
- GPIO4 BCLK, GPIO5 LRCLK, GPIO6 DIN. GPIO47 → R8 5.1 kΩ → SD_MODE. The amplifier's own 100 kΩ pull-down keeps it off
  in reset, because GPIO47 has no pull then. **Never GPIO39**: its pull-up in reset would switch the amplifier on.
- U5 pins 5, 6, 12, 13 (N.C.) open. J3 pin 1 = OUTP, pin 2 = OUTN.
- OUTP, OUTN → J3 → LS1. No resistor, no filter. LS1 has 0.6 mH and 7.2 Ω (Visaton product page), over the 10 µH the
  amplifier needs (`adi-MAX98357A-MAX98357B-rev16.pdf` p.33).
- Worst fault (full DC or a square wave at 5.88 V, coil 20 % low): 6.0 W in an 8 W speaker. A shorted lead is limited by
  the amplifier (2.8 A TYP) and the eFuse.

### 2.7 Keypad

- 4 rows (GPIO7, 8, 9, 15) and 4 columns (GPIO16, 17, 21, 40). Each line: GPIO → 49.9 Ω → U7 or U8 ESD → switches.
- Rows run through U7, columns through U8. The four lines of one array may be swapped for layout.
- Switch terminals 1 and 2 = row, 3 and 4 = column (joined in pairs inside the switch, `aratas-omron-B3W-A075-E1-08.pdf` p.5).
- R30–R33 2.2 kΩ pull each column to 3V3 on the switch side. Contact current 1.21–1.53 mA; the switch needs 1–50 mA at
  3–24 V. The earlier 2.7 kΩ would give 0.99 mA on the lower rail.
- Pressed level ≤ 0.40 V, input low limit 0.78 V. Terminal 5 of every switch (frame) → GND.

## 3. Module pin map (every pin of U1)

Reset state from HDG Tables 9, 10 and 12 (p.19–22) and from the chip datasheet p.16–19, whose notes the HDG leaves out. "Glitch" = a low pulse of about 60 µs at power-up.

| Pin | Name | Net | Dir. | At reset | External parts, notes |
|---|---|---|---|---|---|
| 1, 40 | GND | GND | – | – | |
| 2 | 3V3 | 3V3 | power | – | C4 22 µF + C6 0.1 µF at the pin |
| 3 | EN | CHIP_PU | in | held low by U4 | R39. Must not float |
| 4 | IO4 | I2S_BCLK | out | input, glitch | Amplifier is off then |
| 5 | IO5 | I2S_LRCLK | out | input, glitch | |
| 6 | IO6 | I2S_DOUT | out | input, glitch | |
| 7 | IO7 | KEY_ROW0 | open drain | input, glitch | R22 |
| 8 | IO15 | KEY_ROW3 | open drain | input, glitch | R25 |
| 9 | IO16 | KEY_COL0 | in | input, glitch | R26, R30 |
| 10 | IO17 | KEY_COL1 | in | input, glitch | R27, R31 |
| 11 | IO18 | not connected | – | input, low and high glitch | Spare |
| 12 | IO8 | KEY_ROW1 | open drain | input, glitch | R23 |
| 13 | IO19 | USB_DN | bidir. | USB | R20 |
| 14 | IO20 | USB_DP | bidir. | USB pull-up on | R19 |
| 15 | IO3 | not connected | – | strap, floating | Read only if `EFUSE_STRAP_JTAG_SEL` is burnt: never burn it. No trace, no pad |
| 16 | IO46 | not connected | – | strap, weak pull-down | No trace, no pad |
| 17 | IO9 | KEY_ROW2 | open drain | input, glitch | R24 |
| 18 | IO10 | LCD_CS | out | input, glitch | R35 pull-up |
| 19 | IO11 | LCD_MOSI | out | input, glitch | |
| 20 | IO12 | LCD_SCLK | out | input, glitch | R21 |
| 21 | IO13 | LCD_DC | out | input, glitch | |
| 22 | IO14 | LCD_RES | out | input, glitch | The glitch is a valid reset pulse; harmless |
| 23 | IO21 | KEY_COL2 | in | input | R28, R32 |
| 24 | IO47 | AMP_SD | out | input, no pull, no glitch | R8. Not driven in USB-OTG download mode |
| 25 | IO48 | not connected | – | input | Spare |
| 26 | IO45 | not connected | – | strap, weak pull-down | Sets flash voltage. No trace, no pad |
| 27 | IO0 | BOOT | in | strap, weak pull-up | R34 pull-up, test pad, **no capacitor** (HDG p.18) |
| 28–30 | IO35, 36, 37 | not connected | – | input | Keep free: lost with an octal-PSRAM module |
| 31 | IO38 | BL_PWM | out | input, no pull | R38, R7. Driven low in USB-OTG download mode |
| 32 | IO39 | not connected | – | input, **pull-up** | Spare. The pull-up stays until `EFUSE_DIS_PAD_JTAG` is burnt (`espressif-ESP32-S3-v2.2.pdf` p.17, p.18 note 7) |
| 33 | IO40 | KEY_COL3 | in | input | R29, R33. Driven high in USB-OTG download mode; harmless |
| 34 | IO41 | LCD_SDO | in | input | |
| 35 | IO42 | LCD_TE | in | input | |
| 36 | RXD0 | U0RXD | in | pull-up | Test pad |
| 37 | TXD0 | U0TXD | out | prints at boot | Test pad beside the module. No 499 Ω: there is no trace to radiate |
| 38 | IO2 | CC2_SENSE | analogue in | input, glitch | R16, R18, C16 |
| 39 | IO1 | CC1_SENSE | analogue in | input, glitch | R15, R17, C15 |
| 41 | EPAD | GND | – | – | Soldered, with vias |

Spare: GPIO18, 39, 48 (and 35–37 with the note above).

**Two sides of a series part.** The name in the table is the module side. The far side has its own name: `LCD_SCLK_J2` (R21),
`USB_DP_J1` and `USB_DN_J1` (R19, R20), `AMP_SD_MODE` (R8), `SUPERVISOR_RESET` (R39, U4 side), `SW_ROW0`–`3` and `SW_COL0`–`3`
(R22–R29). Other nets with a name only in the schematic: `BL_GATE`, `BL_DRAIN`, `LED_K1`–`4`, `LCD_IM1_IM2`, `PWR_LED_A`,
`SPK_P`, `SPK_N`.

**ESD arrays U6–U8.** Channels are pads 1, 2, 4, 5. The opposite pads 10, 9, 7, 6 have no connection in the chip and carry the
same net, so the trace runs straight through. Pads 3 and 8 → GND. U6: 1 = CC1, 2 = D−, 4 = D+, 5 = CC2.

## 4. Display connector J2

Panel face up, tail straight into J2: **J2 circuit = 41 − panel pin**. Any fold changes this. Before the symbol is drawn,
draw the panel, tail and connector to scale. Name symbol pins by J2 circuit number.

| Panel pin | J2 circuit | Printed name | Net or tie |
|---|---|---|---|
| 1 | 40 | GND | GND |
| 2, 3, 4, 5 | 39, 38, 37, 36 | NC | Open |
| 6 | 35 | SDO | LCD_SDO |
| 7 | 34 | VDD | 3V3, C7 0.1 µF |
| 8 | 33 | VDDI | 3V3, C8 0.1 µF |
| 9 | 32 | SDA | LCD_MOSI |
| 10 | 31 | CSX | LCD_CS |
| 11 | 30 | DCX | **LCD_SCLK_J2** (the clock in SPI mode) |
| 12 | 29 | WRX | **LCD_DC** (data/command in SPI mode) |
| 13 | 28 | RDX | GND |
| 14–29 | 27–12 | DB0–DB15 | GND, all 16 |
| 30 | 11 | /RES | LCD_RES |
| 31 | 10 | IM0 | GND |
| 32, 33 | 9, 8 | IM1, IM2 | Joined, R37 to **3V3**. Never to LED-A |
| 34, 35, 36, 37 | 7, 6, 5, 4 | LED-K1–K4 | R61–R64 |
| 38 | 3 | LED-A | 5V0 |
| 39 | 2 | GND | GND |
| 40 | 1 | TE | LCD_TE |

## 5. Test points

Labelled round pads on one side. 40 in total.

| Name | Net | Purpose, limits |
|---|---|---|
| VBUS, 5V0, 3V3 | same | Rails, **measure only**. 3V3 must read 3.13–3.24 V. Power the board through J1 or the VBUS pad, never through 5V0 or 3V3: that would drive U2 and U3 backwards past their limits |
| GND ×4 | GND | At J1, U1, U5 and J2 |
| CHIP_PU | CHIP_PU | Reset. May be pulled low; never drive high |
| BOOT | GPIO0 | Low at power-up = download mode |
| U0TXD, U0RXD | same | Guaranteed flashing route; RF test firmware |
| USB_DP, USB_DN | module side of R19, R20 | In line with the trace, small |
| CC1, CC2 | at J1 | Source advertisement |
| CC1_SENSE, CC2_SENSE | GPIO1, GPIO2 | Measure only: 50 kΩ node |
| EFUSE_EN, EFUSE_OVLO | same | Measure only: 143 kΩ and 9 kΩ nodes |
| LCD_SCLK, _MOSI, _CS, _DC, _RES, _SDO, _TE | same | SPI bus |
| BL_GATE, BL_DRAIN | Q1 gate, drain | |
| I2S_BCLK, _LRCLK, _DOUT, AMP_SD | same | |
| KEY_ROW0–3, KEY_COL0–3 | GPIO side of the 49.9 Ω | |

- **Fixture group:** 3V3, CHIP_PU, BOOT, GND, U0RXD, U0TXD in one row on a 2.54 mm grid. It replaces a Tag-Connect
  footprint. Print "3V3 OUT" at its first pad; the supply wire of a programming adapter stays open.
- **No pad on:** EFUSE_ILM (TI: under 50 pF, p.30, p.42; probe R3 if needed), BUCK_SW, GPIO3, GPIO45, GPIO46.

## 6. Layout rules

1. C11 between U2 IN and GND with the smallest loop. R3, C12, C13, C14, C17 and both dividers next to U2, returned to its GND pin, away from BUCK_SW (`ti-TPS2597-SLVSGG5D.pdf` p.42). U3 and C2 directly beside U2 OUT: TI wants at least 1 µF there (p.40, p.42), and C2 serves both. If they cannot sit there, add 1 µF at U2 OUT.
2. ILM trace as short as possible, under 50 pF. Thermal vias under IN and OUT (p.42).
3. R101, R102 and C1 beside J1.
4. C2 against U3 VIN and GND. EN and MODE tied at C2. C3 ground at U3 ground (`ti-TPS629210-SLVSGE0B.pdf` p.40).
5. R13, R14 at the FB pin. VOS from C3's pad. Both away from BUCK_SW and L1 (p.40).
6. No copper and no vias under L1 except its pads (`murata-DFE252012F-spec-JETE243A-0017D-01.pdf` p.7).
7. C4 and C6 at module pin 2. Short CHIP_PU trace.
8. Antenna end over the board edge or a cut-out, 15 mm clear on all sides (HDG p.33). USB and UART pads away from it.
9. C15, C16 at the module pins; R15, R16 near J1.
10. ESD arrays at J1 and at the keypad, before the series resistors. Use the DQA0010A pads and keep the area between pads 3 and 8 clear.
11. D+ and D− as a 90 Ω pair, equal length, over solid ground.
12. No bare copper, unmasked vias or test pads under the FPC tail.
13. C5, C9 at U5. Speaker traces short and together, away from the antenna. Guard SD_MODE with ground.
14. 1210 and 1206 capacitors away from J1's mounting pads, the keypad, screw holes and board edges.
15. Key switches: 1.6 mm board, five 1.2 ±0.05 mm holes, two unplated 1.8 ±0.05 mm boss holes, thermal relief on every pad (`aratas-omron-B3W-A075-E1-08.pdf` p.5).
16. Three global fiducials; local ones at J2, U1, U2 and U5.
17. Solid ground plane under everything except the antenna area.
18. Use the footprints of `../schematic/kicad/`. KiCad's own footprints for the ESD array, the amplifier, SOT-23 and the 1210 capacitor differ from the makers' drawings (`../schematic/output/footprint-check.md`).

## 7. Assembly notes

- All reflow parts on one side. The module sees **one** reflow, peak 240–245 °C, never above 250 °C. MSL 3: 168 h after the
  bag is opened (module datasheet p.47). J2 allows 245 ±5 °C.
- Switches and J3 go in after reflow, by hand or selective solder: 350 °C and 3 s, or 260 °C and 5 s, at most twice. No-clean
  flux, no water wash, no silicone in the case (Omron precautions sheet p.1–2).
- First assembled board: all 16 switches sit flat, click, and read under 1 Ω before the rest are soldered.
- Panel: accept only labels ending `_Rev1B`. J2's actuator is rated for 20 cycles.
- LS1: solder the leads to its tabs; crimp XHP-2 at the board end. Case: 66.5 mm frame, 32 mm deep, 61 mm cut-out, holes
  on a 75.5 mm diagonal.

## 8. Firmware obligations

| # | Rule |
|---|---|
| F1 | Start with backlight and amplifier off. Wait 30 ms, then read CC, before the radio starts. One decision only: under 328 mV at the pin (or within 15 mV of it) = 500 mA source |
| F2 | On a 500 mA source: backlight ≤ 25 %, audio about 8 dB down. Start each sound 100 ms late, so the radio has answered on the air first, and cap Wi-Fi at 13 dBm. Software cannot keep the radio silent: it answers the access point by itself. The chip cannot tell a supply dip from switching on, so write a note in flash before each sound and take it back after it. A note found at start-up means a restart during a sound: step down each time, in the end to no sound with the payment on the screen until a key is pressed. The steps are in `firmware/README.md` (UP-036) |
| F3 | Never enable a pull, or drive, GPIO1 or GPIO2 |
| F4 | Write eFuses only with the radio, audio and backlight off |
| F5 | Never burn `EFUSE_STRAP_JTAG_SEL`. Burn `EFUSE_VDD_SPI_FORCE` + `TIEH` and `EFUSE_DIS_USB_OTG_DOWNLOAD_MODE` at provisioning |
| F6 | LRCLK and BCLK start together. SD_MODE low before I2S stops or is re-routed. 16 kHz with BCLK 512 kHz or 1.024 MHz. Left slot. Wait 7.5 ms after enabling |
| F7 | Audio limited in firmware so the average stays at or below 1.5 W |
| F8 | Keypad rows open drain, idle rows released. At least 10 µs from driving a row to reading it. A key changes state only after readings that outlast the switch's 5 ms bounce (the tested `sb_keypad` scan: one row per 1 ms, four equal samples per key). Refuse a new key only if it could be a phantom: it would complete a rectangle with three keys that are down |
| F9 | Hardware reset of the panel at every start. Read its ID over SDO; report a missing panel with an alert tone. Send the picture all the same, so a broken read line does not cost the display |
| F10 | Backlight PWM ≥ 20 kHz. Dim when idle |
| F11 | Power-loss-safe storage only: power can fail in any write |
| F12 | No automatic light sleep on development units; it stops USB flashing |
| F13 | Factory reset: Clear and Enter held for 8 s from power-on |
| F14 | Never disable the on-chip watchdogs (UP-009) |

## 9. Pin-by-pin check of the new ICs

**U2 TPS25974LRPWR** (whole datasheet read)

| Item | Limit | Here | Result |
|---|---|---|---|
| Pin table p.4 against section 2.2 | 10 pins | All assigned | ok |
| IN absolute maximum p.5 | 28 V | 26.9 V peak on a 4 µH cable | ok on paper; test 6 in section 11 |
| IN slew p.5 | +100 / −10 V/µs | +61 / −4.7 V/µs at plug-in | ok. A dead short of VBUS at J1 may exceed −10 V/µs: **not covered** |
| EN, OVLO, PG, PGTH absolute p.5 | 6.5 V | 6.32 / 4.44 / 0 / 0 V at 21 V, also while VBUS rings (C13, C17) | ok |
| EN recommended p.5 | 5 V, or ≥ 350 kΩ on top | 481 kΩ at lowest | ok |
| OVLO recommended p.5 | 0.5–1.5 V | 1.18 V at 5.5 V | ok in use; 4.44 V only in a fault |
| dVdt, ITIMER capacitor rating p.5 | VIN + 5 V; 4 V | 50 V | ok |
| dVdt above 10 nF needs 100 Ω (p.25) | > 10 nF | 4.7 nF | ok |
| RILM p.6 | 715–6650 Ω | 3320 Ω | ok |
| Response times p.8 | TYP only | – | A hard short is limited by the source for a time TI does not bound |

**U3 TPS629210DRLR** (whole datasheet read)

| Item | Limit | Here | Result |
|---|---|---|---|
| Pin table p.3 against section 2.3 | 8 pins | All assigned | ok |
| VIN, EN, MODE p.4 | 17 V rec., 18 V absolute | 5.88 V | ok |
| Input capacitance p.4 | ≥ 3 µF effective | 4.71 µF | ok |
| Output capacitance p.4 | 10–100 µF effective | 28–76 µF with the module | ok |
| Coil p.4 | 1.0, 2.2 or 4.7 µH | 2.2 µH | ok |
| Current p.4 | 1 A | 0.52 A | ok |
| R14 p.20 | ≤ 300 kΩ, lower is better | 10 kΩ | ok |

## 10. What paper cannot close

- The buck's droop and overshoot in a Wi-Fi burst. Typical pictures only.
- Hot-plug peaks: ideal model, no contact bounce.
- Static discharge into VBUS: 20 V at the eFuse by calculation with ideal parts (budget 2), no datasheet rating. Test it.
- 500 mA operation: rests on Espressif's typical current.
- DC in a stalled speaker coil. Visaton gives no DC rating and no tolerance on 7.2 Ω.
- Soldering the B3W on a multilayer board: checked on the first assembled board.
- The supervisor may trip as low as 2.871 V; the module's minimum is 3.0 V.
- A 20 V short from VBUS to D+ or D− inside a damaged plug. The ESD array stands off 5.5 V only.

## 11. Tests on the first board, in this order

The last two can destroy the board. Test 7 comes first because it is the milder one. The full procedures, with limits and a record sheet, are in
[`../bring-up/`](../bring-up/README.md). A bench supply on the VBUS pad gives no CC level, so the firmware stays at its
lowest limits: for tests 2 to 4, put 10 kΩ from the VBUS pad to the CC1 pad, and remove it before going over 5.5 V.

| # | Open point | Test | Pass |
|---|---|---|---|
| 1 | Amplifier quiet in reset | Hold CHIP_PU low, release, watch AMP_SD and listen. Repeat with BOOT held low | Under 0.08 V until the firmware speaks, no click |
| 2 | Good chargers | 5.25 V and 5.5 V sources: 50 plug-ins each, then full volume, muted at its loudest | Always starts. Never drops out at 5.25 V. At 5.5 V this counts if the board's own lockout level is at least 5.632 V (section 2.2) |
| 3 | Buck droop in a Wi-Fi burst | Probe 3V3 while sending, with sound and backlight on | 3.04–3.30 V |
| 4 | Heat | One hour at full load in the closed case, in the warmest room expected | U2 and U3 under 105 °C |
| 5 | Shorts | 5V0 and 3V3 each, on a strong and a weak charger. Then unplug for 5 seconds | Recovers, nothing hot |
| 7 | Charger running away | Terminal on. Ramp the supply from 5 V to 9 V at 1 and 2 V/ms. Probe 5V0 | 5V0 under 6.0 V |
| 6 | Live 20 V plug-in | 20 plug-ins each with 0.3, 1, 2 and 3 m cables: first 9 V, then 12 V, then 21 V. Probe VBUS at C11 with a short ground spring, and EFUSE_EN | VBUS under 28 V, EN under 6.5 V, 5V0 stays at 0 V |

Static discharge into VBUS, the shell and the keys, and the radio pre-scan, belong to the lab tests.
