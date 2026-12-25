# Placement check

Written by `tools/lay_check.py`. Lengths in mm.

**198 checks, 0 failed.** Board 90 x 178 mm.

## Netlist

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| every netlist part once on the board, nothing else | 129 parts | no difference | ok |
| screw holes and fiducials of lay_data.py present | 17 | 17 | ok |
| footprint of every part as in the netlist | all | no difference | ok |
| net of every pad as in the netlist | 414 pads | no difference | ok |
| every part where placement.csv puts it | all | no difference | ok |

## Room

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| courtyards do not overlap | none | none | ok |
| part to board edge, closest is J3 (assembly page of the board maker) | 3.10 | at least 3 | ok |
| module pads to board edge | 0.79 | at least 0.7 | ok |
| J1 pads to board edge | 1.70 | at least 0.5 | ok |
| rule 14: C1 to board edge | 8.70 | at least 5 | ok |
| rule 14: C1 to the nearest screw circle | 35.21 | at least 5 | ok |
| rule 14: C1 to the shell pads of J1 and to the keys | 6.88 | at least 5 | ok |
| rule 14: C2 to board edge | 26.05 | at least 5 | ok |
| rule 14: C2 to the nearest screw circle | 18.50 | at least 5 | ok |
| rule 14: C2 to the shell pads of J1 and to the keys | 26.78 | at least 5 | ok |
| rule 14: C3 to board edge | 22.00 | at least 5 | ok |
| rule 14: C3 to the nearest screw circle | 13.50 | at least 5 | ok |
| rule 14: C3 to the shell pads of J1 and to the keys | 32.95 | at least 5 | ok |
| rule 14: C4 to board edge | 5.30 | at least 5 | ok |
| rule 14: C4 to the nearest screw circle | 29.06 | at least 5 | ok |
| rule 14: C4 to the shell pads of J1 and to the keys | 10.66 | at least 5 | ok |
| rule 14: C5 to board edge | 10.50 | at least 5 | ok |
| rule 14: C5 to the nearest screw circle | 13.85 | at least 5 | ok |
| rule 14: C5 to the shell pads of J1 and to the keys | 43.35 | at least 5 | ok |

## Antenna (rule 8)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| antenna points to the top edge | 0 degrees | 0 degrees | ok |
| antenna clear of the board under it | 0.25 | at least 0 | ok |
| antenna past the top edge of the board | 0.25 | at most 1 | ok |
| board beside the module on the outer side | 1.80 | at most 2 | ok |
| width of the cut-out beside the antenna | 15.20 | at least 15 | ok |
| antenna to cable plug in J1 | 15.72 | at least 15 | ok |
| antenna to J1 | 17.08 | at least 15 | ok |
| antenna to J2 | 29.15 | at least 15 | ok |
| antenna to display frame | 34.45 | at least 15 | ok |
| antenna to display tail | 27.21 | at least 15 | ok |
| antenna to speaker frame | 31.50 | at least 15 | ok |
| antenna to J3 | 46.50 | at least 15 | ok |
| antenna to screw H2 | 32.75 | at least 15 | ok |
| parts nearer than 15 mm: only the module and its own small parts | C10 C4 C6 FID6 R39 U1 U4 | C10 C4 C6 FID6 R39 U1 U4 | ok |
| rule area of the module footprint | 48.0 x 21.0 on 4 layers | 48 x 21 on 4 layers | ok |
| rule area to the board under and beside it | 0.20 | at least 0 | ok |
| pad USB_DP to the antenna | 19.16 | at least 14 | ok |
| pad USB_DN to the antenna | 14.37 | at least 14 | ok |
| pad U0TXD to the antenna | 4.50 | at least 4 | ok |
| pad U0RXD to the antenna | 4.50 | at least 4 | ok |

## Display

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| panel pin n over circuit 41 - n, solder tails away from the panel | 40 of 40 | all | ok |
| panel inside the board, smallest margin | 3.00 | at least 2.5 | ok |
| tail longer than its way to J2 (shortest and longest tail) | 0.40 to 1.40 | at least 0 | ok |
| rule 12: parts and front pads under the display | none | none | ok |
| rule 12: vias under the display | 0 | 0 | ok |
| rule 12: parts and front pads under the tail | none | none | ok |
| rule 12: vias under the tail | 0 | 0 | ok |
| rule 12: parts and front pads under the wide part of the tail | none | none | ok |
| rule 12: vias under the wide part of the tail | 0 | 0 | ok |
| wall between the display and the first key row | 2.90 | at least 2 | ok |

## Heights

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| height known for every footprint | all | all | ok |
| highest part on the front, J1, under the case front at 6.5 | 3.46 | at most 5.5 | ok |
| back of the panel with its pins over the board | 2.21 | at least 1 | ok |
| outer face of the case front inside the range of the key maker | 8.50 | 8 to 9 | ok |
| parts on the back | J3 | J3 only, soldered after the reflow | ok |
| J3 with its plug to the speaker frame | 2.80 | at least 2 | ok |
| key pins over the speaker | none | none | ok |

## eFuse (rules 1, 2)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| C11 to pin IN of U2 | 0.90 | at most 1 | ok |
| C11 ground to the ground pins of U2 | 2.21 | at most 2.5 | ok |
| R3 to pin ILM | 0.97 | at most 1.1 | ok |
| stray capacitance on ILM, pF, from the pad and a 0.2 mm track over 0.105 mm of prepreg | 0.64 | at most 5 | ok |
| C12 to its pin | 1.15 | at most 2.5 | ok |
| C14 to its pin | 1.19 | at most 2.5 | ok |
| C13 to its pin | 1.85 | at most 2.5 | ok |
| C17 to its pin | 1.87 | at most 2.5 | ok |
| R11 to its pin | 3.16 | at most 5 | ok |
| R12 to its pin | 1.99 | at most 5 | ok |
| R4 to its pin | 3.81 | at most 5 | ok |
| R5 to its pin | 2.48 | at most 5 | ok |
| C2 to pin OUT of U2 | 1.60 | at most 2.5 | ok |
| U3 to pin OUT of U2 | 4.33 | at most 6 | ok |
| R3 away from BUCK_SW | 6.76 | at least 5 | ok |
| C12 away from BUCK_SW | 5.16 | at least 5 | ok |
| C13 away from BUCK_SW | 8.44 | at least 5 | ok |
| C14 away from BUCK_SW | 8.51 | at least 5 | ok |
| C17 away from BUCK_SW | 9.82 | at least 5 | ok |
| R4 away from BUCK_SW | 12.57 | at least 5 | ok |
| R5 away from BUCK_SW | 11.11 | at least 5 | ok |
| R11 away from BUCK_SW | 5.91 | at least 5 | ok |
| R12 away from BUCK_SW | 6.97 | at least 5 | ok |

## Input (rule 3)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| R101 to the VBUS pads of J1 | 1.60 | at most 7 | ok |
| R101 to C1 | 3.62 | at most 5 | ok |
| R102 to the VBUS pads of J1 | 4.10 | at most 7 | ok |
| R102 to C1 | 1.12 | at most 5 | ok |

## Converter (rules 4 to 6)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| C2 to VIN of U3 | 0.93 | at most 1.5 | ok |
| C2 ground to the ground pin of U3 | 1.10 | at most 2.5 | ok |
| EN and MODE pins to C2 | 1.10 | at most 2 | ok |
| C3 ground to the ground of U3 | 3.61 | at most 4 | ok |
| L1 to pin SW | 1.03 | at most 1.5 | ok |
| L1 to C3 | 1.70 | at most 2.5 | ok |
| R13 to pin FB | 1.63 | at most 2.5 | ok |
| R14 to pin FB | 0.98 | at most 1.5 | ok |
| VOS pin to the pad of C3 | 4.94 | at most 7 | ok |
| FB parts away from BUCK_SW and L1 | 2.42 | at least 1.5 | ok |
| rule area under L1 present | 1 | 1 | ok |

## Module (rules 7, 9)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| C6 to module pin 2 | 1.08 | at most 2 | ok |
| C4 to module pin 2 | 4.72 | at most 6.5 | ok |
| R39 to the CHIP_PU pin | 1.01 | at most 2 | ok |
| R21 to the SCLK pin | 1.62 | at most 3 | ok |
| C15 to its module pin (no room beside the pin, see floorplan.md) | 19.76 | at most 24 | ok |
| C15 beside its divider resistor | 0.72 | at most 1.5 | ok |
| C16 to its module pin (no room beside the pin, see floorplan.md) | 21.68 | at most 24 | ok |
| C16 beside its divider resistor | 0.72 | at most 1.5 | ok |
| R15 to J1 | 12.55 | at most 13 | ok |
| R16 to J1 | 4.13 | at most 13 | ok |

## USB and ESD (rules 10, 11)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| U6 to J1 | 1.78 | at most 2.5 | ok |
| R19 to its module pin | 2.57 | at most 3 | ok |
| U6 comes before R19, seen from J1 | 20.48 | at least 5 | ok |
| R20 to its module pin | 2.57 | at most 3 | ok |
| U6 comes before R20, seen from J1 | 19.06 | at least 5 | ok |
| difference of the shortest D+ and D- ways | 2.57 | at most 3 | ok |
| longest shortest way, U6 to module | 35.07 | at most 40 | ok |
| U7 carries the row lines | SW_ROW0 SW_ROW1 SW_ROW2 SW_ROW3 | 4 lines | ok |
| U7 to the first key row | 13.00 | at most 15 | ok |
| U7 between the keys and the series resistors | yes | yes | ok |
| U8 carries the col lines | SW_COL0 SW_COL1 SW_COL2 SW_COL3 | 4 lines | ok |
| U8 to the first key row | 13.00 | at most 15 | ok |
| U8 between the keys and the series resistors | yes | yes | ok |
| rule area between pads 3 and 8 of every array | 3 | 3 | ok |

## Audio (rule 13)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| C9 to VDD of U5 | 0.72 | at most 1.5 | ok |
| C5 to VDD of U5 | 2.38 | at most 4 | ok |
| J3 to the outputs of U5 | 7.18 | at most 10 | ok |
| R8 to pin SD_MODE | 1.07 | at most 2 | ok |

## Display parts

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| C7 to its J2 pads | 1.54 | at most 2.5 | ok |
| C8 to its J2 pads | 1.40 | at most 2.5 | ok |
| R61 to its J2 pad | 8.48 | at most 13 | ok |
| R62 to its J2 pad | 9.29 | at most 13 | ok |
| R63 to its J2 pad | 10.62 | at most 13 | ok |
| R64 to its J2 pad | 12.30 | at most 13 | ok |

## Keys (rule 15)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| keys on the 18 mm grid, rows and columns as in the netlist | 16 of 16 | all | ok |
| holes: 5 plated 1.2 and 2 bare 1.8 per key | {(1.8, False): 32, (1.2, True): 80} | 80 and 32 | ok |
| thermal relief on every key pad | yes | yes | ok |
| board thickness against the 1.6 mm of the switch maker | 1.55 | 1.6 ±10 % | ok |
| case post to the nearest key pad | 2.77 | at least 2 | ok |
| screw circle to the nearest key pad | 2.34 | at least 1 | ok |

## Assembly (rules 7, 16, 17)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| reflow parts on the back | none | none | ok |
| global fiducials | 3 | 3 | ok |
| global fiducials: area of their triangle, share of the board | 0.33 | at least 0.25 | ok |
| local fiducials at J2, farthest | 3.40 | 2, at most 8 | ok |
| local fiducials at U1, farthest | 7.20 | 2, at most 8 | ok |
| local fiducials at U2, farthest | 5.44 | 2, at most 8 | ok |
| local fiducials at U5, farthest | 3.73 | 2, at most 8 | ok |
| ground plane on layer 2, share of the board area | 0.94 | at least 0.9 | ok |
| plane in one piece | 1 | 1 | ok |

## Test pads (section 5)

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| pads | 40 | 40 | ok |
| all on the back | yes | yes | ok |
| programming row: nets from the left, seen from the front | 3V3 CHIP_PU BOOT GND U0RXD U0TXD | 3V3 CHIP_PU BOOT GND U0RXD U0TXD | ok |
| programming row on a 2.54 mm grid | yes | yes | ok |
| programming row: pad size | 1.50 | at least 1.5 | ok |
| pad U0TXD to its module pin | 1.45 | at most 3 | ok |
| pad U0RXD to its module pin | 3.99 | at most 5 | ok |
| pad CHIP_PU to its module pin | 2.89 | at most 4 | ok |
| name of every part and pad printed | 129 names | all | ok |
| centre to centre, closest TP10 and TP11 | 2.54 | at least 2.4 | ok |
| probe to the next soldered pin, closest TP1 and J1 | 2.96 | at least 1.5 | ok |
| probe to a screw circle | 2.75 | at least 0.5 | ok |
| probe to a case post | 26.08 | at least 0.5 | ok |
| probe to J3 | 7.88 | at least 2 | ok |

## Shortest tree of the net

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| VBUS, 11 pads | 38.59 | at most 45 | ok |
| VBUS_DAMP, 3 pads | 5.61 | at most 9 | ok |
| 5V0, 11 pads | 86.10 | at most 95 | ok |
| BUCK_SW, 2 pads | 1.95 | at most 3 | ok |
| BUCK_FB, 3 pads | 3.24 | at most 6 | ok |
| EFUSE_ILM, 2 pads | 1.68 | at most 3 | ok |
| EFUSE_ITIMER, 2 pads | 2.31 | at most 4 | ok |
| EFUSE_DVDT, 2 pads | 2.11 | at most 4 | ok |
| EFUSE_OVLO, 5 pads | 7.51 | at most 12 | ok |
| EFUSE_EN, 5 pads | 7.90 | at most 11 | ok |
| CHIP_PU, 3 pads | 7.03 | at most 9 | ok |
| SUPERVISOR_RESET, 2 pads | 8.93 | at most 14 | ok |
| USB_DP_J1, 5 pads | 26.15 | at most 34 | ok |
| USB_DN_J1, 5 pads | 24.43 | at most 34 | ok |
| USB_DP, 3 pads | 4.92 | at most 7 | ok |
| USB_DN, 3 pads | 5.24 | at most 7 | ok |
| SPK_P, 2 pads | 8.59 | at most 11 | ok |
| SPK_N, 2 pads | 8.71 | at most 11 | ok |
| AMP_SD_MODE, 2 pads | 2.04 | at most 4 | ok |
| I2S_BCLK, 3 pads | 46.18 | at most 50 | ok |
| I2S_LRCLK, 3 pads | 47.33 | at most 50 | ok |
| I2S_DOUT, 3 pads | 46.35 | at most 50 | ok |
| LCD_SCLK, 3 pads | 2.78 | at most 5 | ok |
| LCD_SCLK_J2, 2 pads | 51.29 | at most 65 | ok |
| LCD_MOSI, 3 pads | 51.28 | at most 65 | ok |
| LCD_CS, 4 pads | 52.77 | at most 65 | ok |
| LCD_DC, 3 pads | 56.62 | at most 70 | ok |
| LCD_RES, 3 pads | 67.23 | at most 75 | ok |
| CC1, 6 pads | 14.31 | at most 17 | ok |
| CC2, 6 pads | 9.72 | at most 14 | ok |
| U0TXD, 2 pads | 2.95 | at most 4 | ok |
| U0RXD, 2 pads | 5.65 | at most 6 | ok |
| 3V3, 22 pads | 176.45 | at most 230 | ok |

## KiCad

| Check | Measured | Limit | |
| --- | --- | --- | --- |
| board size inside the assembly limit for 0.5 mm pitch | 90 x 178.25 | 250 x 250 | ok |
| design rule check, only missing tracks allowed | 310 missing tracks, nothing else | nothing else | ok |
| board against the schematic files | no difference | no difference | ok |
