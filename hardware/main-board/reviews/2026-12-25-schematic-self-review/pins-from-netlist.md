# Pins as they are in the netlist

Written by `schematic/tools/sb_pin_report.py` from `schematic/output/soundbox-main.net`. The datasheet column is read from the
text of the PDF, not typed. Test pads are in square brackets.

## U1 ESP32-S3-WROOM-1-N16

Source: espressif-ESP32-S3-WROOM-1 v1.8 p.11-12.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | GND | GND | GND |  |
| 2 | 3V3 | 3V3 | 3V3 | C3 22 µF 25 V X7S to GND; C4 22 µF 25 V X7S to GND; C6 0.1 µF 100 V X7R to GND; C7 0.1 µF 100 V X7R to GND; C8 0.1 µF 100 V X7R to GND; C10 0.1 µF 100 V X7R to GND; L1 2.2 µH 20 % to BUCK_SW; R9 1.02 kΩ to PWR_LED_A; and 9 more [TP3] |
| 3 | EN | EN | CHIP_PU | R39 1.02 kΩ to SUPERVISOR_RESET [TP8] |
| 4 | IO4 | IO4 | I2S_BCLK | U5.16 [TP29] |
| 5 | IO5 | IO5 | I2S_LRCLK | U5.14 [TP30] |
| 6 | IO6 | IO6 | I2S_DOUT | U5.1 [TP31] |
| 7 | IO7 | IO7 | KEY_ROW0 | R22 49.9 Ω to SW_ROW0 [TP33] |
| 8 | IO15 | IO15 | KEY_ROW3 | R25 49.9 Ω to SW_ROW3 [TP36] |
| 9 | IO16 | IO16 | KEY_COL0 | R26 49.9 Ω to SW_COL0 [TP37] |
| 10 | IO17 | IO17 | KEY_COL1 | R27 49.9 Ω to SW_COL1 [TP38] |
| 11 | IO18 | IO18 | open |  |
| 12 | IO8 | IO8 | KEY_ROW1 | R23 49.9 Ω to SW_ROW1 [TP34] |
| 13 | IO19 | IO19 | USB_DN | R20 22 Ω to USB_DN_J1 [TP13] |
| 14 | IO20 | IO20 | USB_DP | R19 22 Ω to USB_DP_J1 [TP12] |
| 15 | IO3 | IO3 | open |  |
| 16 | IO46 | IO46 | open |  |
| 17 | IO9 | IO9 | KEY_ROW2 | R24 49.9 Ω to SW_ROW2 [TP35] |
| 18 | IO10 | IO10 | LCD_CS | J2.31; R35 5.1 kΩ to 3V3 [TP22] |
| 19 | IO11 | IO11 | LCD_MOSI | J2.32 [TP21] |
| 20 | IO12 | IO12 | LCD_SCLK | R21 22 Ω to LCD_SCLK_J2 [TP20] |
| 21 | IO13 | IO13 | LCD_DC | J2.29 [TP23] |
| 22 | IO14 | IO14 | LCD_RES | J2.11; R36 5.1 kΩ to 3V3 [TP24] |
| 23 | IO21 | IO21 | KEY_COL2 | R28 49.9 Ω to SW_COL2 [TP39] |
| 24 | IO47 | IO47 | open |  |
| 25 | IO48 | IO48 | open |  |
| 26 | IO45 | IO45 | open |  |
| 27 | IO0 | IO0 | BOOT | R34 5.1 kΩ to 3V3 [TP9] |
| 28 | IO35 | IO35 | open |  |
| 29 | IO36 | IO36 | open |  |
| 30 | IO37 | IO37 | open |  |
| 31 | IO38 | IO38 | BL_PWM | R38 1.02 kΩ to BL_GATE |
| 32 | IO39 | IO39 | AMP_SD | R8 5.1 kΩ to AMP_SD_MODE [TP32] |
| 33 | IO40 | IO40 | KEY_COL3 | R29 49.9 Ω to SW_COL3 [TP40] |
| 34 | IO41 | IO41 | LCD_SDO | J2.35 [TP25] |
| 35 | IO42 | IO42 | LCD_TE | J2.1 [TP26] |
| 36 | RXD0 | RXD0 | U0RXD |  [TP11] |
| 37 | TXD0 | TXD0 | U0TXD |  [TP10] |
| 38 | IO2 | IO2 | CC2_SENSE | C16 0.1 µF 100 V X7R to GND; R16 100 kΩ to CC2; R18 100 kΩ to GND [TP17] |
| 39 | IO1 | IO1 | CC1_SENSE | C15 0.1 µF 100 V X7R to GND; R15 100 kΩ to CC1; R17 100 kΩ to GND [TP16] |
| 40 | GND | GND | GND |  |
| 41 | EPAD | EPAD | GND |  |

## U2 TPS25974LRPWR

Source: ti-TPS2597-SLVSGG5D p.4.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | EN/UVLO | EN/UVLO | EFUSE_EN | R4 499 kΩ to VBUS; R5 200 kΩ to GND [TP18] |
| 2 | OVLO | OVLO | EFUSE_OVLO | C13 10 nF 50 V X7R to GND; R11 43.2 kΩ 0.1 % to VBUS; R12 11.5 kΩ 0.1 % to GND [TP19] |
| 3 | PG | PG | GND |  |
| 4 | PGTH | PGTH | GND |  |
| 5 | IN | IN | VBUS | C11 0.1 µF 100 V X7R to GND; R4 499 kΩ to EFUSE_EN; R11 43.2 kΩ 0.1 % to EFUSE_OVLO; R101 2.2 Ω 5 % 1 W pulse to VBUS_DAMP; R102 2.2 Ω 5 % 1 W pulse to VBUS_DAMP [TP1] |
| 6 | OUT | OUT | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 7 | DVDT | DVDT | EFUSE_DVDT | C12 10 nF 50 V X7R to GND |
| 8 | GND | GND | GND |  |
| 9 | ILM | ILM | EFUSE_ILM | R3 3.32 kΩ to GND |
| 10 | ITIMER | ITIMER | EFUSE_ITIMER | C14 10 nF 50 V X7R to GND |

## U3 TPS629210DRLR

Source: ti-TPS629210-SLVSGE0B p.3.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | FB/VSET | FB | BUCK_FB | R13 43.2 kΩ 0.1 % to 3V3; R14 10.0 kΩ 0.1 % to GND |
| 2 | PG | PG | GND |  |
| 3 | VOS | VOS | 3V3 | C3 22 µF 25 V X7S to GND; C4 22 µF 25 V X7S to GND; C6 0.1 µF 100 V X7R to GND; C7 0.1 µF 100 V X7R to GND; C8 0.1 µF 100 V X7R to GND; C10 0.1 µF 100 V X7R to GND; L1 2.2 µH 20 % to BUCK_SW; R9 1.02 kΩ to PWR_LED_A; and 9 more [TP3] |
| 4 | SW | SW | BUCK_SW | L1 2.2 µH 20 % to 3V3 |
| 5 | GND | GND | GND |  |
| 6 | VIN | VIN | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 7 | EN | EN | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 8 | MODE/S-CONF | MODE | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |

## U4 TLV809EA29DBZR

Source: ti-TLV803E p.4 figure 6-1.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | GND | GND | GND |  |
| 2 | ~{RESET} | ~{RESET} | SUPERVISOR_RESET | R39 1.02 kΩ to CHIP_PU |
| 3 | VDD | VDD | 3V3 | C3 22 µF 25 V X7S to GND; C4 22 µF 25 V X7S to GND; C6 0.1 µF 100 V X7R to GND; C7 0.1 µF 100 V X7R to GND; C8 0.1 µF 100 V X7R to GND; C10 0.1 µF 100 V X7R to GND; L1 2.2 µH 20 % to BUCK_SW; R9 1.02 kΩ to PWR_LED_A; and 9 more [TP3] |

## U5 MAX98357AETE+T

Source: adi-MAX98357A p.15.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | DIN | DIN | I2S_DOUT | U1.6 [TP31] |
| 2 | GAIN_SLOT | GAIN_SLOT | GND |  |
| 3 | GND | GND | GND |  |
| 4 | ~{SD_MODE} | ~{SD_MODE} | AMP_SD_MODE | R8 5.1 kΩ to AMP_SD |
| 5 | N.C. | N.C. | open |  |
| 6 | N.C. | N.C. | open |  |
| 7 | VDD | VDD | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 8 | VDD | VDD | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 9 | OUTP | OUTP | SPK_P | J3.1 |
| 10 | OUTN | OUTN | SPK_N | J3.2 |
| 11 | GND | GND | GND |  |
| 12 | N.C. | N.C. | open |  |
| 13 | N.C. | N.C. | open |  |
| 14 | LRCLK | LRCLK | I2S_LRCLK | U1.5 [TP30] |
| 15 | GND | GND | GND |  |
| 16 | BCLK | BCLK | I2S_BCLK | U1.4 [TP29] |
| 17 | EP | EP | GND |  |

## U6 TPD4E05U06DQAR

Source: ti-TPDxE05U06 p.4.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | D1+ | D1+ | CC1 | J1.A5; R1 5.1 kΩ to GND; R15 100 kΩ to CC1_SENSE [TP14] |
| 2 | D1- | D1- | USB_DN_J1 | J1.A7; J1.B7; R20 22 Ω to USB_DN |
| 3 | GND | GND | GND |  |
| 4 | D2+ | D2+ | USB_DP_J1 | J1.A6; J1.B6; R19 22 Ω to USB_DP |
| 5 | D2- | D2- | CC2 | J1.B5; R2 5.1 kΩ to GND; R16 100 kΩ to CC2_SENSE [TP15] |
| 6 | NC | NC | CC2 | J1.B5; R2 5.1 kΩ to GND; R16 100 kΩ to CC2_SENSE [TP15] |
| 7 | NC | NC | USB_DP_J1 | J1.A6; J1.B6; R19 22 Ω to USB_DP |
| 8 | GND | GND | GND |  |
| 9 | NC | NC | USB_DN_J1 | J1.A7; J1.B7; R20 22 Ω to USB_DN |
| 10 | NC | NC | CC1 | J1.A5; R1 5.1 kΩ to GND; R15 100 kΩ to CC1_SENSE [TP14] |

## U7 TPD4E05U06DQAR

Source: ti-TPDxE05U06 p.4.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | D1+ | D1+ | SW_ROW0 | R22 49.9 Ω to KEY_ROW0; SW1.1; SW1.2; SW2.1; SW2.2; SW3.1; SW3.2; SW4.1; and 1 more |
| 2 | D1- | D1- | SW_ROW1 | R23 49.9 Ω to KEY_ROW1; SW5.1; SW5.2; SW6.1; SW6.2; SW7.1; SW7.2; SW8.1; and 1 more |
| 3 | GND | GND | GND |  |
| 4 | D2+ | D2+ | SW_ROW2 | R24 49.9 Ω to KEY_ROW2; SW9.1; SW9.2; SW10.1; SW10.2; SW11.1; SW11.2; SW12.1; and 1 more |
| 5 | D2- | D2- | SW_ROW3 | R25 49.9 Ω to KEY_ROW3; SW13.1; SW13.2; SW14.1; SW14.2; SW15.1; SW15.2; SW16.1; and 1 more |
| 6 | NC | NC | SW_ROW3 | R25 49.9 Ω to KEY_ROW3; SW13.1; SW13.2; SW14.1; SW14.2; SW15.1; SW15.2; SW16.1; and 1 more |
| 7 | NC | NC | SW_ROW2 | R24 49.9 Ω to KEY_ROW2; SW9.1; SW9.2; SW10.1; SW10.2; SW11.1; SW11.2; SW12.1; and 1 more |
| 8 | GND | GND | GND |  |
| 9 | NC | NC | SW_ROW1 | R23 49.9 Ω to KEY_ROW1; SW5.1; SW5.2; SW6.1; SW6.2; SW7.1; SW7.2; SW8.1; and 1 more |
| 10 | NC | NC | SW_ROW0 | R22 49.9 Ω to KEY_ROW0; SW1.1; SW1.2; SW2.1; SW2.2; SW3.1; SW3.2; SW4.1; and 1 more |

## U8 TPD4E05U06DQAR

Source: ti-TPDxE05U06 p.4.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | D1+ | D1+ | SW_COL0 | R26 49.9 Ω to KEY_COL0; R30 2.2 kΩ to 3V3; SW1.3; SW1.4; SW5.3; SW5.4; SW9.3; SW9.4; and 2 more |
| 2 | D1- | D1- | SW_COL1 | R27 49.9 Ω to KEY_COL1; R31 2.2 kΩ to 3V3; SW2.3; SW2.4; SW6.3; SW6.4; SW10.3; SW10.4; and 2 more |
| 3 | GND | GND | GND |  |
| 4 | D2+ | D2+ | SW_COL2 | R28 49.9 Ω to KEY_COL2; R32 2.2 kΩ to 3V3; SW3.3; SW3.4; SW7.3; SW7.4; SW11.3; SW11.4; and 2 more |
| 5 | D2- | D2- | SW_COL3 | R29 49.9 Ω to KEY_COL3; R33 2.2 kΩ to 3V3; SW4.3; SW4.4; SW8.3; SW8.4; SW12.3; SW12.4; and 2 more |
| 6 | NC | NC | SW_COL3 | R29 49.9 Ω to KEY_COL3; R33 2.2 kΩ to 3V3; SW4.3; SW4.4; SW8.3; SW8.4; SW12.3; SW12.4; and 2 more |
| 7 | NC | NC | SW_COL2 | R28 49.9 Ω to KEY_COL2; R32 2.2 kΩ to 3V3; SW3.3; SW3.4; SW7.3; SW7.4; SW11.3; SW11.4; and 2 more |
| 8 | GND | GND | GND |  |
| 9 | NC | NC | SW_COL1 | R27 49.9 Ω to KEY_COL1; R31 2.2 kΩ to 3V3; SW2.3; SW2.4; SW6.3; SW6.4; SW10.3; SW10.4; and 2 more |
| 10 | NC | NC | SW_COL0 | R26 49.9 Ω to KEY_COL0; R30 2.2 kΩ to 3V3; SW1.3; SW1.4; SW5.3; SW5.4; SW9.3; SW9.4; and 2 more |

## J2 54132-4062

Source: newhaven rev11 p.5, molex SD-54132-064.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | P40_TE | P40_TE | LCD_TE | U1.35 [TP26] |
| 2 | P39_GND | P39_GND | GND |  |
| 3 | P38_LED-A | P38_LED-A | 5V0 | C2 10 µF 16 V X7R to GND; C5 10 µF 16 V X7R to GND; C9 0.1 µF 100 V X7R to GND [TP2] |
| 4 | P37_LED-K4 | P37_LED-K4 | LED_K4 | R64 130 Ω 0.25 W to BL_DRAIN |
| 5 | P36_LED-K3 | P36_LED-K3 | LED_K3 | R63 130 Ω 0.25 W to BL_DRAIN |
| 6 | P35_LED-K2 | P35_LED-K2 | LED_K2 | R62 130 Ω 0.25 W to BL_DRAIN |
| 7 | P34_LED-K1 | P34_LED-K1 | LED_K1 | R61 130 Ω 0.25 W to BL_DRAIN |
| 8 | P33_IM2 | P33_IM2 | LCD_IM1_IM2 | R37 1.02 kΩ to 3V3 |
| 9 | P32_IM1 | P32_IM1 | LCD_IM1_IM2 | R37 1.02 kΩ to 3V3 |
| 10 | P31_IM0 | P31_IM0 | GND |  |
| 11 | P30_/RES | P30_/RES | LCD_RES | R36 5.1 kΩ to 3V3; U1.22 [TP24] |
| 12 | P29_DB15 | P29_DB15 | GND |  |
| 13 | P28_DB14 | P28_DB14 | GND |  |
| 14 | P27_DB13 | P27_DB13 | GND |  |
| 15 | P26_DB12 | P26_DB12 | GND |  |
| 16 | P25_DB11 | P25_DB11 | GND |  |
| 17 | P24_DB10 | P24_DB10 | GND |  |
| 18 | P23_DB9 | P23_DB9 | GND |  |
| 19 | P22_DB8 | P22_DB8 | GND |  |
| 20 | P21_DB7 | P21_DB7 | GND |  |
| 21 | P20_DB6 | P20_DB6 | GND |  |
| 22 | P19_DB5 | P19_DB5 | GND |  |
| 23 | P18_DB4 | P18_DB4 | GND |  |
| 24 | P17_DB3 | P17_DB3 | GND |  |
| 25 | P16_DB2 | P16_DB2 | GND |  |
| 26 | P15_DB1 | P15_DB1 | GND |  |
| 27 | P14_DB0 | P14_DB0 | GND |  |
| 28 | P13_RDX | P13_RDX | GND |  |
| 29 | P12_WRX | P12_WRX | LCD_DC | U1.21 [TP23] |
| 30 | P11_DCX | P11_DCX | LCD_SCLK_J2 | R21 22 Ω to LCD_SCLK |
| 31 | P10_CSX | P10_CSX | LCD_CS | R35 5.1 kΩ to 3V3; U1.18 [TP22] |
| 32 | P9_SDA | P9_SDA | LCD_MOSI | U1.19 [TP21] |
| 33 | P8_VDDI | P8_VDDI | 3V3 | C3 22 µF 25 V X7S to GND; C4 22 µF 25 V X7S to GND; C6 0.1 µF 100 V X7R to GND; C7 0.1 µF 100 V X7R to GND; C8 0.1 µF 100 V X7R to GND; C10 0.1 µF 100 V X7R to GND; L1 2.2 µH 20 % to BUCK_SW; R9 1.02 kΩ to PWR_LED_A; and 9 more [TP3] |
| 34 | P7_VDD | P7_VDD | 3V3 | C3 22 µF 25 V X7S to GND; C4 22 µF 25 V X7S to GND; C6 0.1 µF 100 V X7R to GND; C7 0.1 µF 100 V X7R to GND; C8 0.1 µF 100 V X7R to GND; C10 0.1 µF 100 V X7R to GND; L1 2.2 µH 20 % to BUCK_SW; R9 1.02 kΩ to PWR_LED_A; and 9 more [TP3] |
| 35 | P6_SDO | P6_SDO | LCD_SDO | U1.34 [TP25] |
| 36 | P5_NC | P5_NC | open |  |
| 37 | P4_NC | P4_NC | open |  |
| 38 | P3_NC | P3_NC | open |  |
| 39 | P2_NC | P2_NC | open |  |
| 40 | P1_GND | P1_GND | GND |  |
| MP | – | NAILS | GND |  |

## J1 USB4105-GF-A

Source: drawing without readable text; compared by eye with gct-USB4105-drawing-revB4 p.1.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| A1 | – | GND | GND |  |
| A4 | – | VBUS | VBUS | C11 0.1 µF 100 V X7R to GND; R4 499 kΩ to EFUSE_EN; R11 43.2 kΩ 0.1 % to EFUSE_OVLO; R101 2.2 Ω 5 % 1 W pulse to VBUS_DAMP; R102 2.2 Ω 5 % 1 W pulse to VBUS_DAMP [TP1] |
| A5 | – | CC1 | CC1 | R1 5.1 kΩ to GND; R15 100 kΩ to CC1_SENSE; U6.1; U6.10 [TP14] |
| A6 | – | Dp1 | USB_DP_J1 | R19 22 Ω to USB_DP; U6.4; U6.7 |
| A7 | – | Dn1 | USB_DN_J1 | R20 22 Ω to USB_DN; U6.2; U6.9 |
| A8 | – | SBU1 | open |  |
| A9 | – | VBUS | VBUS | C11 0.1 µF 100 V X7R to GND; R4 499 kΩ to EFUSE_EN; R11 43.2 kΩ 0.1 % to EFUSE_OVLO; R101 2.2 Ω 5 % 1 W pulse to VBUS_DAMP; R102 2.2 Ω 5 % 1 W pulse to VBUS_DAMP [TP1] |
| A12 | – | GND | GND |  |
| B1 | – | GND | GND |  |
| B4 | – | VBUS | VBUS | C11 0.1 µF 100 V X7R to GND; R4 499 kΩ to EFUSE_EN; R11 43.2 kΩ 0.1 % to EFUSE_OVLO; R101 2.2 Ω 5 % 1 W pulse to VBUS_DAMP; R102 2.2 Ω 5 % 1 W pulse to VBUS_DAMP [TP1] |
| B5 | – | CC2 | CC2 | R2 5.1 kΩ to GND; R16 100 kΩ to CC2_SENSE; U6.5; U6.6 [TP15] |
| B6 | – | Dp2 | USB_DP_J1 | R19 22 Ω to USB_DP; U6.4; U6.7 |
| B7 | – | Dn2 | USB_DN_J1 | R20 22 Ω to USB_DN; U6.2; U6.9 |
| B8 | – | SBU2 | open |  |
| B9 | – | VBUS | VBUS | C11 0.1 µF 100 V X7R to GND; R4 499 kΩ to EFUSE_EN; R11 43.2 kΩ 0.1 % to EFUSE_OVLO; R101 2.2 Ω 5 % 1 W pulse to VBUS_DAMP; R102 2.2 Ω 5 % 1 W pulse to VBUS_DAMP [TP1] |
| B12 | – | GND | GND |  |
| SH | – | SHELL | GND |  |

## Q1 AO3400A

Source: no pin numbers in the datasheet; compared by eye with aos-AO3400A p.1.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | – | G | BL_GATE | R7 100 kΩ to GND; R38 1.02 kΩ to BL_PWM [TP27] |
| 2 | – | S | GND |  |
| 3 | – | D | BL_DRAIN | R61 130 Ω 0.25 W to LED_K1; R62 130 Ω 0.25 W to LED_K2; R63 130 Ω 0.25 W to LED_K3; R64 130 Ω 0.25 W to LED_K4 [TP28] |

## D1 APT1608SURCK red

Source: compared by eye with kingbright-APT1608SURCK p.1.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | – | K | GND |  |
| 2 | – | A | PWR_LED_A | R9 1.02 kΩ to 3V3 |

## J3 B2B-XH-A

Source: jst-XH catalogue p.5; the speaker leads follow.

| Pin | Datasheet | Symbol | Net | On the same net |
|---|---|---|---|---|
| 1 | – | Pin_1 | SPK_P | U5.9 |
| 2 | – | Pin_2 | SPK_N | U5.10 |

174 pins listed, 0 differences between datasheet and symbol names.
