# Bring-up: from bare board to tested terminal

25 December 2026. **Nobody has done this yet. No board exists.** Every expected value comes from the design record, a
datasheet or a calculation. When a real board disagrees, write it down: the paper may be wrong.

| File | What you do with it |
|---|---|
| `assembly.md` | Check the parts, solder the board, fit switches, speaker lead, display and key tops |
| `first-power.md` | Measure without power, first power, thresholds, reset, put the firmware in |
| `functional-test.md` | Display, keys, sound, USB detection, Wi-Fi, sale, power cuts, reset, update |
| `stress-test.md` | The seven tests of section 11 of the design record. The last two can destroy the board |
| `test-record.csv` | One row per measurement. Copy it for each board and fill in the last five columns |
| `check.py` | Proves that pads, nets, limits and commands in these files match the design files |

## Order of work

Do not skip. Each step protects the next one.

1. `assembly.md` sections 1 to 3: check parts, reflow, inspect.
2. `first-power.md`, all of it. The board has no switches, no speaker and no display yet.
3. `assembly.md` sections 4 to 8: switches, speaker lead, display, key tops.
4. `functional-test.md`.
5. `stress-test.md`.

Why power comes before the switches: a switch can be soldered only twice. Do not spend 16 of them on a dead board.

**When a value is outside its limits, stop.** Switch off, write the value down, find the cause. Do not try the next step to
see what happens.

## How to read the tables

- `RES-01`, `PWR-03` and so on are rows of `test-record.csv`. The source of every limit stands there.
- `TP3 (3V3)` means test pad 3, which sits on the net 3V3. `R3.1 (EFUSE_ILM)` means pin 1 of R3.
- **TYP** means typical. The maker does not promise it. It is never a limit.
- "Expect" is what a good board should show. "Limits" is where you must stop.
- Calculated limits hold for a new board near room temperature. They include 1.4 % for a hand-held meter where that matters.
- Datasheet names are files in `../datasheets/`. The PDF files may be missing in your copy. The three `manifest` files there
  give the address and the checksum of each.

## Tools

| Tool | Needs |
|---|---|
| Bench supply | 0 to 21 V, 3 A, adjustable current limit that goes down to 50 mA, output **not** tied to earth |
| Second supply | 0 to 10 V, 1.5 A, only for test 7 of `stress-test.md` |
| Multimeter | 0.5 % on DC volts, 10 MΩ input, 0.1 Ω steps, diode range |
| Oscilloscope | 2 channels, 50 MHz or more, single shot, two 10x probes, a **ground spring** for the probe tip |
| Soldering iron | Temperature controlled, 350 °C, fine tip and 1.5 mm chisel tip |
| Reflow oven or hot plate | With a profile. Two thermocouples |
| Magnifier | 10x or a USB microscope |
| USB serial adapter | **3.3 V** signals. Check with the meter: its TX pin must stay under 3.6 V |
| USB-C cables | C to C: 0.3, 1, 2 and 3 m. One A to C |
| USB-C plug with screw terminals | VBUS, GND and CC brought out. It feeds the bench supply into J1 |
| Three USB chargers | One each of 500 mA, 1.5 A and 3 A class. See `functional-test.md` section 6 |
| Small parts | 10 kΩ, 22 kΩ, 56 kΩ (5 %); 0.1 Ω 2 W; 10 Ω and 15 Ω 5 W; 2.2 Ω 5 W; 470 µF 35 V; a 3 A Schottky diode; a push button and a toggle switch for 5 A |
| PC | Linux, this repository, ESP-IDF v6.1.1, `uv`, `ncat`, `espeak-ng` and `ffmpeg` |

## Where the pads are

- All 40 test pads are on the **back**. The parts are on the front. J3 is on the back too.
- The names are printed beside the pads. If print and these files disagree, the net in the netlist counts.
- Programming row, 2.54 mm apart. Seen from the **back**, with the USB socket up, from left to right:
  TP10 (U0TXD), TP11 (U0RXD), TP5 (GND), TP9 (BOOT), TP8 (CHIP_PU), TP3 (3V3).
  This is the order of `../layout/placement.csv` on the day of writing. The routing is not finished: read the print.
- Ground pads: TP4 (GND) at the USB socket, TP5 (GND) at the module, TP6 (GND) at the amplifier, TP7 (GND) at the display socket.
  Use the one named in the row.

Nets without a test pad: `AMP_SD_MODE`, `BL_PWM`, `BUCK_FB`, `BUCK_SW`, `EFUSE_DVDT`, `EFUSE_ILM`, `EFUSE_ITIMER`,
`LCD_IM1_IM2`, `LCD_SCLK_J2`, `LED_K1`, `LED_K2`, `LED_K3`, `LED_K4`, `PWR_LED_A`, `SPK_N`, `SPK_P`, `SUPERVISOR_RESET`,
`SW_COL0`, `SW_COL1`, `SW_COL2`, `SW_COL3`, `SW_ROW0`, `SW_ROW1`, `SW_ROW2`, `SW_ROW3`, `USB_DN_J1`, `USB_DP_J1`,
`VBUS_DAMP`.

Do not probe `BUCK_FB`, `BUCK_SW`, `EFUSE_DVDT` or `EFUSE_ITIMER` with power on. A probe changes how U2 and U3 behave, and a slip
from `BUCK_SW` to its neighbour destroys U3. For the others a part pin is named where one is needed.

## What can destroy the board

| Never | Because |
|---|---|
| Feed TP2 (5V0) or TP3 (3V3) | Drives U2 and U3 backwards, past their limits. Power goes in through J1 or TP1 (VBUS) only |
| Swap plus and minus on TP1 (VBUS) | U2 stands −0.3 V at its input. There is no protection against it |
| Turn the supply over 5.50 V by hand, except in THR-03 | The amplifier stands 6 V. THR-03 stops at 5.90 V |
| Leave the bench CC resistor on when the supply goes over 5.50 V | It lifts CC1 and the module pin behind it |
| Drive TP8 (CHIP_PU) high | U4 drives this net. Pull it to ground or leave it alone |
| Connect the supply wire of a serial adapter | It would feed the 3V3 net |
| Connect a serial adapter with 5 V signals, or before the board has power | The module pins stand 0.3 V over their supply, so 3.5 V, and nothing while the board is off |
| Plug or unplug the display with power on, or push the cable in at an angle | 5V0 sits between ground and a backlight pin in J2 |
| Clip a scope ground to a speaker wire, or to anything that is not GND | Both speaker wires are driven. The scope ground is earth |
| Have a PC on J1 and the bench supply on TP1 (VBUS) at the same time | The supply feeds the PC's port |
| Use the diode range from TP2 (5V0) to TP1 (VBUS) | U2 may not have more than 0.3 V from output to input |
| Lay the board on metal | The key pins stand up to 2 mm out of the back. The pads carry power |
| Heat the module twice in the oven, or over 250 °C | `../design/architecture.md` section 7 |
| Wash the board, or use an ultrasonic bath | Water gets into the switches. Ultrasound breaks the crystal in the module |
| Burn an eFuse, or flash a release build | It cannot be undone. Use the `dev` build only |

## Your own safety

- 5 V is harmless to touch. The heat is not: a shorted part reaches over 100 °C in seconds. Do not test with a finger. Use
  the thermocouple.
- Wear safety glasses in tests 5, 6 and 7. A capacitor can burst.
- Solder with the window open. Wash your hands afterwards.
- The metal of the scope and of the PC is earth. Keep the bench supply's output floating, so that only one point of the board is
  tied to earth.
- Discharge yourself on earthed metal before you touch the board. Wear a wrist strap when you handle the bare board.

## Check these files

Run `python3 check.py` in this folder after every change of the schematic, the budget or these files. It needs Python only.
`python3 check.py --faults` puts faults in on purpose and shows that each is found. It does not read the datasheets: page
numbers were checked by hand.
