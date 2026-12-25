# Planted faults

Written by `tools/sb_faults.py`. One fault at a time in a temporary copy; the gates of `tools/sb_check.py` run on the copy.
The gate "generated" (files equal a fresh build) is left out because it would see every edited file.

Untouched copy: all gates pass.

| # | Fault | Caught by | First message of the expected gate |
|---|---|---|---|
| 1 | USB D+ and D− swapped at the module | connections | U1.13: record USB_DN, schematic USB_DP |
| 2 | R39 (reset series resistor) missing | erc, connections, bom | R39: in parts.md, not in the schematic |
| 3 | R3 drawn as 2.32 kΩ instead of 3.32 kΩ | bom | R3: value 2.32 kΩ 1 %, parts.md 3.32 kΩ 1 % |
| 4 | U4 ordered as TLV809ER29DBZR, a lookalike with another pinout | bom | U4: MPN TLV809ER29DBZR, parts.md TLV809EA29DBZR |
| 5 | LCD_MOSI and LCD_CS shorted by a wire | erc, connections, test points, firmware | J2.32: record LCD_MOSI, schematic LCD_CS |
| 6 | J2 numbered the other way round (circuit = panel pin) | connections, no-connects, pin names, panel to connector | J2.1: symbol says P1_GND, record P40_TE |
| 7 | J2 footprint with circuit 1 on the wrong side | footprint drawings, panel to connector | panel pin 1 lands on circuit 1, the symbol calls that circuit P40_TE |
| 8 | U2 pins 9 and 10 (ILM, ITIMER) swapped in the symbol | connections, pin names | U2.10: symbol says ILM, record ITIMER |
| 9 | AMP_SD on GPIO39, which has a pull-up in reset | connections, no-connects, pin names, off in reset, firmware | AMP_SD is on 32: GPIO39, pull-up until EFUSE_DIS_PAD_JTAG is burnt |
| 10 | Test pad TP18 on EFUSE_OVLO instead of EFUSE_EN | test points | TP18 is labelled EFUSE_EN but sits on EFUSE_OVLO |
| 11 | The programming row in another order in the design record | test points | the record gives the fixture row in another order |
| 12 | A no-connect flag missing at the module | erc, no-connects | 18 no-connect flags and 19 open pins, expected 19 |
| 13 | U2 footprint numbered mirrored, as seen from below | footprint drawings | footprint TI_RPW0010A_VQFN-HR-10_2x2mm: pads 2 and 9, centre to centre is -1.800, maker 1.800 (ti-TPS2597-SLVSGG5D p.52) |
| 14 | Power light D1 the wrong way round | connections | D1.1: record GND, schematic PWR_LED_A |
| 15 | ERC rule "pin not connected" switched off | erc | ERC rules switched off: ['pin_not_connected', 'simulation_model_issue'] |
| 16 | A capacitor added on the BOOT strap | connections, bom | C99.1 on BOOT: not in the record |
| 17 | U3 with the footprint of the ESD array | symbol pins = pads | U3: symbol TPS629210DRLR and footprint TI_DQA0010A_USON-10_1x2.5mm differ in ['10', '9'] |
| 18 | U3 pointing to the datasheet of U2 | bom | U3: no manifest row with both ti-TPS2597-SLVSGG5D.pdf and TPS629210DRLR |
| 19 | Keypad rows 2 and 3 swapped at the switches | connections | SW10.1: record SW_ROW2, schematic SW_ROW3 |
| 20 | R37 (IM1, IM2) pulled to 5V0 instead of 3V3 | connections | R37: record between 3V3 and LCD_IM1_IM2, schematic 5V0 and LCD_IM1_IM2 |
| 21 | Ground missing at R12, so the lockout never trips correctly | erc, connections, no-connects | R12: record between EFUSE_OVLO and GND, schematic EFUSE_OVLO and None |
| 22 | Design record: IO5 carries another net | connections | U1.5: record I2S_BCLK, schematic I2S_LRCLK |
| 23 | Design record: sentence about R35 changed | record | sentence no longer in architecture.md: R35 5.1 kΩ pulls CSX to 3V3 |
| 24 | Design record: another coil | bom | L1: MPN DFE252012F-2R2M=P2, parts.md DFE252012F-1R0M=P2 |
| 25 | Firmware: LCD_DC on another GPIO | firmware | firmware has LCD_DC on GPIO14, schematic has LCD_RES there |

25 of 25 faults caught by the expected gate.
