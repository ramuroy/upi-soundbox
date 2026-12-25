# Main board schematic: self-review

25 Dec 2026. **This is a self-review: the author of the schematic checked it. It does not replace the independent
review, which is a separate step and is still to do.** Nothing here releases the schematic for layout.

Checked: `../../schematic/output/soundbox-main.net`, the netlist KiCad exports. The generator scripts were not used as a
source. The full list, 174 pins with net and neighbours, is in [`pins-from-netlist.md`](pins-from-netlist.md).

**Later the same day** two independent reviews changed the schematic (UP-035): the amplifier enable moved from GPIO39 to
GPIO47, C17 was added, C12, C13, R101 and R102 have new values, R36 is gone. The text below is left as written. It was
wrong about pin 32: GPIO39 has a pull-up in reset. The pin list file is generated and shows the present state.

## Result

No pin is wired against its datasheet. 149 pin names were read from the text of the PDFs by a script and agree with the
netlist. The 24 pins of J1, Q1, D1 and J3 have no usable text in their datasheets and were compared by eye. The
remaining pin is the pair of fitting nails of J2.

The points in "Open" need a person or another reviewer.

Drawing the schematic also found names and small gaps in the design record. They were corrected there the same day: one
name per reference (R61–R64, R101, R102) and per net (I2S_DOUT, LCD_SCLK_J2), the state of the unused pins of J1, U5 and
U6–U8, and the reason for the tie at U2 pin 4. The schematic did not change electrically.

## Pin by pin

### U1 ESP32-S3-WROOM-1-N16 (module datasheet v1.8, p.11–13, p.41)

| Pins | Datasheet | Netlist | Result |
|---|---|---|---|
| 1, 40, 41 | GND, GND, EPAD | GND | ok |
| 2 | 3V3 | 3V3 | ok |
| 3 EN | Must not float; RC delay advised (p.41) | Driven by U4 through R39, 130–270 ms delay (SLVSES2J p.9) instead of the RC | ok, differs from the advice on purpose |
| 27 IO0 | Boot strap, high for normal start | R34 5.1 kΩ to 3V3, TP9, no capacitor | ok |
| 15 IO3, 16 IO46, 26 IO45 | Straps | Open, internal state holds | ok |
| 13 IO19, 14 IO20 | USB D−, D+ | R20 to J1 D−, R19 to J1 D+ | ok, not swapped |
| 28, 29, 30 | IO35–IO37, free on a module without octal PSRAM | Open | ok |
| 24, 25 | IO47, IO48 | Open | ok |
| 36, 37 | RXD0, TXD0 | TP11, TP10 only | ok. Espressif advises 499 Ω on TXD0; the record leaves it out because there is no trace |
| 38, 39 | IO2, IO1: ADC1 | CC2_SENSE, CC1_SENSE, 100 kΩ : 100 kΩ with 0.1 µF | ok |
| Others | GPIO | As in the record; the firmware header has the same numbers | ok |

### U2 TPS25974LRPWR (SLVSGG5D p.4–6, p.30)

| Pin | Datasheet | Netlist | Result |
|---|---|---|---|
| 1 EN/UVLO | Do not leave floating | R4 499 kΩ to VBUS, R5 200 kΩ to GND | ok |
| 2 OVLO | Do not leave floating (this part has OVLO here, not a second name) | R11 43.2 kΩ, R12 11.5 kΩ, C13 10 nF | ok |
| 3 PG | Open drain; up to 6.5 V | GND | ok, not used |
| 4 PGTH | Input; −0.3 to 6.5 V | GND | ok, not used |
| 5 IN | Supply | VBUS | ok |
| 6 OUT | Output | 5V0 | ok |
| 7 DVDT | Capacitor to GND | C12 10 nF | ok |
| 8 GND | Ground | GND | ok |
| 9 ILM | Resistor to GND, under 50 pF, do not leave floating | R3 3.32 kΩ, no test pad | ok |
| 10 ITIMER | Capacitor to GND | C14 10 nF | ok |

### U3 TPS629210DRLR (SLVSGE0B p.3, p.11)

| Pin | Datasheet | Netlist | Result |
|---|---|---|---|
| 1 FB/VSET | Divider | R13 43.2 kΩ to 3V3, R14 10.0 kΩ to GND | ok |
| 2 PG | Open drain | GND | ok, not used |
| 3 VOS | Output capacitor | 3V3 | ok |
| 4 SW | Coil | L1 | ok |
| 5 GND | Ground | GND | ok |
| 6 VIN | Supply | 5V0 | ok |
| 7 EN | Do not leave unconnected | 5V0 | ok |
| 8 MODE/S-CONF | High: external divider, forced PWM (table 8-1, line 2) | 5V0 | ok |

### U4 TLV809EA29DBZR (SLVSES2J p.3, figure 6-1 on p.4, p.6)

| Pin | Datasheet | Netlist | Result |
|---|---|---|---|
| 1 | GND. This holds for part numbers without R or V before the package letters | GND | ok |
| 2 | RESET, push-pull, active low, 5 mA at most | R39 1.02 kΩ to CHIP_PU | ok. Pulling TP8 low by hand draws about 3.2 mA |
| 3 | VDD | 3V3 | ok |

### U5 MAX98357AETE+T (rev 16 p.7, p.15, p.17)

| Pin | Datasheet | Netlist | Result |
|---|---|---|---|
| 1 DIN | Data in | U1 IO6 | ok |
| 2 GAIN_SLOT | To GND: 12 dB | GND | ok |
| 3, 11, 15 GND | Ground | GND | ok |
| 4 SD_MODE | Low: off. Above 1.5 V: left channel | U1 IO39 through R8 5.1 kΩ; internal pull-down 92–108 kΩ | ok |
| 5, 6, 12, 13 | No connection | Open | ok |
| 7, 8 VDD | Supply | 5V0 | ok |
| 9 OUTP, 10 OUTN | Speaker | J3.1, J3.2 | ok |
| 14 LRCLK, 16 BCLK | Clocks | U1 IO5, IO4 | ok |
| EP (17) | Not connected inside; to a ground plane | GND | ok |

### U6, U7, U8 TPD4E05U06DQAR (SLVSBO7O p.4)

| Pins | Datasheet | U6 | U7 | U8 |
|---|---|---|---|---|
| 1 and 10 | Channel 1, NC opposite | CC1 | SW_ROW0 | SW_COL0 |
| 2 and 9 | Channel 2, NC opposite | USB_DN_J1 | SW_ROW1 | SW_COL1 |
| 3, 8 | GND | GND | GND | GND |
| 4 and 7 | Channel 3, NC opposite | USB_DP_J1 | SW_ROW2 | SW_COL2 |
| 5 and 6 | Channel 4, NC opposite | CC2 | SW_ROW3 | SW_COL3 |

The NC pads carry the net of the pad opposite, for straight-through routing, which TI names as their use.

### J2 display connector (Newhaven rev 11 p.4, p.5; Molex SD-54132-064 rev G)

All 40 circuits carry the panel signal that lands on them, circuit = 41 − panel pin. This was derived again from the two
drawings by geometry; see [`display-connector.pdf`](../../schematic/drawings/display-connector.pdf).

| Panel pin | Signal | Netlist | Result |
|---|---|---|---|
| 1, 39 | GND | GND | ok |
| 2–5 | NC | Open | ok |
| 6 SDO, 9 SDA, 10 CSX | SPI | LCD_SDO, LCD_MOSI, LCD_CS | ok |
| 11 | SCL in 4-wire SPI | LCD_SCLK_J2 | ok |
| 12 | DCX in 4-wire SPI | LCD_DC | ok. The table prints WRX and DCX; pin 12 is D/C in this mode |
| 7, 8 | VDD, VDDI | 3V3 | ok |
| 13–29 | RDX and data bus, not used: VDDI or DGND (ST7789VI p.34) | GND | ok |
| 30 | /RES | LCD_RES | ok |
| 31, 32, 33 | IM0, IM1, IM2 = 0, 1, 1 for 4-wire SPI | GND, and 3V3 through R37 | ok |
| 34–37 | LED cathodes 1–4 | R61–R64 to Q1 | ok |
| 38 | LED anode | 5V0 | ok |
| 40 | TE | LCD_TE | ok |

### Other parts, compared by eye

| Part | Datasheet | Netlist | Result |
|---|---|---|---|
| J1 USB4105-GF-A, drawing rev B4 p.1 | A4, A9, B4, B9 VBUS; A5 CC1; B5 CC2; A6, B6 D+; A7, B7 D−; A8, B8 SBU; rest and shell GND | The same; A8 and B8 open | ok |
| Q1 AO3400A, rev 3.1 p.1 and PO-00001 p.1 | Drain alone on one side; from the top with the drain up, gate left and source right | 1 gate, 2 source, 3 drain | ok, see Open 1 |
| D1 APT1608SURCK, V22A p.1 | 1 cathode, 2 anode | 1 GND, 2 to R9 | ok |
| J3 B2B-XH-A, catalogue p.5 | Two pins | 1 OUTP, 2 OUTN | ok, polarity of the speaker is free |

## Open

1. **Q1 pin numbers.** The AOS datasheet names the leads in a picture and gives no numbers. 1, 2, 3 are the usual SOT-23
   order and match the picture.
2. **KOA and Susumu land patterns.** The library has none for these resistors. KiCad's 0603 and 1206 pads are used.
3. **Module ground pad.** KiCad's footprint has one 3.9 mm square; Espressif draws nine 0.9 mm squares, 3.7 mm overall.
4. **Amplifier land pattern.** Closed: ADI 90-0031 rev C is now in the datasheet library, and the footprint has its
   dimensions.
5. **TPS25974L behaviour with PG and PGTH at ground.** Inside the ratings on p.5; TI does not describe it as a
   recommended connection for unused pins.
6. Values, tolerances and currents were not calculated again here. They stand on the design record and its two paper
   reviews.
7. Everything in section 10 of the [design record](../../design/architecture.md) stays open.
