# Routing of the main board

Draft A, 25 December 2026. Units and origin: `README.md`. Measured values with their limits: `output/check-results.md`.

**State: every net is routed, none is open.** All copper was drawn for this board, as text in `copper/`, and is laid by script.
The last full run gave 260 checks with none failed, KiCad's design rules included, and 51 planted faults, all found. The maker's files were read back and
agree with the board in 18 of 18 points. The copper has been looked at layer by layer. No second person has reviewed it, and nothing has been ordered.

## What is where

| Layer | Carries |
|---|---|
| 1, front | Parts, USB pair, display bus, short wide power areas, key rows |
| 2 | Ground, nothing else, no track |
| 3 | VBUS, 5V0 and 3V3 areas, ground in the rest |
| 4, back | Slow lines, key columns, test pads, ground in the rest |

| File in `copper/` | Nets |
|---|---|
| `10-power.txt` | VBUS, VBUS_DAMP, 5V0, 3V3, and the grounds of their parts |
| `20-efuse.txt` | EFUSE_ILM, EFUSE_ITIMER, EFUSE_DVDT, EFUSE_EN, EFUSE_OVLO |
| `30-converter.txt` | BUCK_SW, BUCK_FB, sense line of the 3.3 V converter |
| `40-usb.txt` | USB_DP, USB_DN and their J1 side, CC1, CC2 |
| `50-audio.txt` | SPK_P, SPK_N, AMP_SD_MODE |
| `60-display.txt` | LCD_MOSI, LCD_CS, LCD_SCLK, LCD_SCLK_J2, LCD_DC, LCD_IM1_IM2, LED_K1 to K4, BL_DRAIN, BL_GATE |
| `70-keypad.txt` | SW_ROW0 to 3, SW_COL0 to 3 |
| `75-module.txt` | SUPERVISOR_RESET, CHIP_PU, BOOT, U0RXD, U0TXD and the small nets around them |
| `80-lanes.txt` | KEY_ROW0 to 3, KEY_COL0 to 3, I2S_BCLK, I2S_LRCLK, I2S_DOUT, AMP_SD, BL_PWM, LCD_TE, LCD_SDO, LCD_RES, CC1_SENSE, CC2_SENSE |
| `90-stitch.txt` | Ground vias over the whole board. Written by `tools/lay_stitch.py`, not by hand |
| `reviewed.csv` | Where the pads of each net were when its copper was last looked at |

The format is described at the top of `tools/lay_copper.py`.

## How the critical nets run, and why

**VBUS, before the eFuse.** This copper sees everything the charger can give, so it is short, sits on layer 3 inside the board and
keeps 0.40 mm from everything else there. It goes straight from J1 to U2. The narrowest place is 3.23 mm; the eFuse limit
of 1.98 A needs 2.81 mm for a rise of 10 K. Its areas add up to 140 mm². The ground vias of R1 and C1 were moved out of its way, because
they had pinched it to 1.4 mm.

**eFuse U2.** Pins IN and OUT each have six vias as a heat path. The resistor of the current limit is joined by a straight
track. Every ground pin has its own via into layer 2.

**3.3 V converter U3.** C2, U3 and C3 share one ground area on layer 1. The switch node is as small as the coil allows, and no copper of layer 1
and no via lies under the coil. The sense line runs separately to the pad of C3, so it does not see the drop in the power copper.

**5 V to the amplifier.** Layer 3, at least 2.06 mm wide; 1.3 A needs 1.57 mm. From J1 to the amplifier and back, copper and eFuse
together lose 52 mV at 1.3 A, with the copper at 60 °C.

**USB pair.** Layer 1 from J1 to R19 and R20, no layer change, over closed ground. 0.16 mm wide, 0.20 mm apart. 28.7 mm from the ESD array to the
resistors, 1.1 mm difference. The two contacts of each line are joined on opposite sides of the socket's pad row, so nothing crosses. The board uses
full speed only (12 Mbit/s).

**Display bus.** Layer 1 over closed ground. J2 and the module have MOSI and CS in opposite order. MOSI therefore dips under CS once, for about
3 mm at x 50. There is no via under the display tail. Tracks do run there: the case rule forbids bare copper, not copper under solder mask.

**Slow lines.** The pins on the left of the module go down on layer 4, the pins on the right go to the left. They cross in the empty
area below the module (x 65 to 84, y 32 to 36), where the crossing pieces are on layer 1. No line runs above y 10, because of the antenna.
Eight key lines arrive in another order than the resistors need, so they are sorted on layer 1 at y 78 to 84. That costs two more vias
on five of the eight lines, which does not matter for keys.

**Keypad.** Rows on layer 1, columns on layer 4. Each line meets the ESD array first, then its resistor.

**Ground.** Vias are at least about 1.45 mm apart where there was a choice, so that the planes keep copper between them. No hole in
layer 2 is longer than 3 mm except at plated and bare holes. Every signal via has a ground via within 3 mm. Exceptions: CC1_SENSE and
CC2_SENSE, which carry a DC level, and D+ and D−, whose vias only lead to a test pad.

## Parts moved for the routing

- C15, C16, R17, R18 are turned by 180°, and the CC2 pair now stands above the CC1 pair. The lines at the board edge no longer cross.
- R34 stands beside the BOOT pin.
- R61 to R64, R37, C10 and C12 moved by a few millimetres, and so did 15 of the 40 test pads and four fiducials.
- The programming row, connectors, keys, screws and posts did not move.

## Numbers behind the checks

| Value | Source |
|---|---|
| Copper 33 µm outside, 25 µm inside, 20 µm in holes | Our own careful assumption, thinner than the 35 µm that is ordered |
| Width for a rise of 10 K | IPC-2221B formula |
| 0.7 A for each via | Our own limit |
| Current limit 1.98 A | Largest value of the eFuse setting |
| eFuse resistance 22.9 mΩ | 18.3 mΩ, the maximum at 25 °C in TI's data sheet, plus 25 % for heat. The 25 % is an estimate |
| USB pair 90.6 Ω | IPC-2141 formula. An estimate, not a field solver |

## The owner's autorouter

It ran once, with three net orders, on an earlier state of this board: power, USB, display bus, converter and keypad were drawn, and 39 connections of
17 slow nets were open. **None of its copper is in the board.**

| | Autorouter, best of three orders | By hand |
|---|---|---|
| Connections open | 2 (the other orders 3 and 4) | 0 |
| Track width | 31 pieces at 0.16 mm | 0.20 mm or more |
| I2S_BCLK | 123 mm, 8 vias | 51 mm, 2 vias |
| I2S_DOUT | 56 mm, 5 vias (174 mm in another order) | 49 mm, 2 vias |
| KEY_ROW0 | 92 mm, 4 vias (146 mm and 11 vias in another order) | 90 mm, 2 vias |
| KEY_COL0 | 133 mm, 6 vias | 92 mm, 4 vias |
| LCD_RES | 118 mm, 9 vias | 89 mm, 4 vias |
| LCD_SDO | 76 mm, 2 vias | 108 mm, 5 vias |
| LCD_TE | 114 mm, 6 vias | 129 mm, 5 vias |

It broke no clearance and left the drawn copper alone. Its report named the narrow place, the left pin column of the module, and the
hand routing solved that place first, as one bundle. It was better on LCD_SDO, which is slow, so the longer way does no harm there. Placement changed by a few
millimetres between the two, so the lengths compare only roughly.

## Open points

No net is open. These points are left before an order:

1. A second person looks at the board: power path, USB, converter, footprints against data sheets.
2. The questions to the board maker in `output/fab/order-notes.md` have to be answered. Nobody has been asked yet.
3. The points for the owner in `floorplan.md`.
4. Not measured, only calculated: heating, impedance, antenna range, tail heights of the display.

## Next steps, in this order

1. Read this file and `floorplan.md`, then look at `drawings/layer-1.png` to `layer-4.png` and at the board in KiCad.
2. Run `sh tools/run-all.sh`. It must end with "all passed".
3. Get the review of point 1 above. Put changes into `placement.csv` or `copper/`, never into the board file.
4. Ask the board maker. Change `fabrication.md` and `tools/lay_data.py` if an answer changes a limit.
5. Run everything again and order from `output/fab/`.

**To change copper:** edit the file in `copper/`, run `python3 tools/lay_stitch.py`, then `python3 tools/lay_check.py`. Look at the
result. Then run `python3 tools/lay_copper.py accept` and `sh tools/run-all.sh`. When a pad moves, the check names every net whose copper
was drawn for the old place.

## Starting on another PC

Used here: Linux, KiCad 10.0.9 with `kicad-cli` and the Python module `pcbnew`, Python 3 with numpy 2.5.5, shapely 2.2.0, matplotlib and
Pillow, and the programs `gerbv` and `pdftoppm` (poppler). Another KiCad version may write the files a little differently, so a comparison
with the committed files can show changes that mean nothing.

Set `TMPDIR` to a folder on a disk with a few gigabytes free when `/tmp` is small. Apart from these programs, the scripts need nothing from outside this repository.
The schematic's netlist and parts list are read from `../schematic/`.
