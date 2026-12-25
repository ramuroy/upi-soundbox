# First power

The board has passed `assembly.md` section 3. **No switches, no speaker, no display.** Nothing is plugged in.
The board stands on insulating spacers with its back up, so that you can reach the pads.

Contents: 1 resistance, 2 two volts and three volts, 3 five volts, 4 thresholds, 5 reset and start, 6 firmware by USB,
7 firmware by serial line, 8 the log.

## 1. Without power

1. Set the meter to ohms. Touch the two leads together. Remember this value and subtract it from readings under 10 Ω.
2. Go down the table. "Red" is the plus lead, "black" the minus lead. The direction matters: a chip conducts one way.
3. Wait until the number stands still. A capacitor charges first. That takes up to 5 seconds.
4. Write every value down.

**Stop at once** if RES-01, RES-02 or RES-03 is under its limit. Do not apply power.

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| RES-01 | TP1 (VBUS) red, TP4 (GND) black | 51 | 20 to 52.3 kΩ | Near 0: solder bridge at J1 or U2, or C1 or C11 cracked. Too high: R4, R5, R11 or R12 open |
| RES-02 | TP2 (5V0) red, TP5 (GND) black | over 10, rising | at least 1 kΩ | Near 0: C2, C5 or C9 cracked, bridge at U2, U3 or U5 |
| RES-03 | TP3 (3V3) red, TP5 (GND) black | 53 or less | 1 to 54.8 kΩ | Near 0: C3 or C4 cracked, bridge under U1. Too high: R13 or R14 open. Do not apply power: 3V3 would be wrong |
| RES-04 | TP14 (CC1) red, TP4 (GND) black | 4.97 | 4.82 to 5.12 kΩ | R1 wrong or open, bridge at U6 or J1 |
| RES-05 | TP15 (CC2) red, TP4 (GND) black | 4.97 | 4.82 to 5.12 kΩ | R2 wrong or open, bridge at U6 or J1 |
| RES-06 | TP16 (CC1_SENSE) red, TP5 (GND) black | 51 | 46.1 to 52.8 kΩ | 100: R15 open. About 105: R17 open. Near 0: C15 |
| RES-07 | TP17 (CC2_SENSE) red, TP5 (GND) black | 51 | 46.1 to 52.8 kΩ | 100: R16 open. About 105: R18 open. Near 0: C16 |
| RES-08 | TP18 (EFUSE_EN) red, TP4 (GND) black | 147 | 139.6 to 151.3 kΩ | 200: R4 open. Over 500: R5 open. Do not apply power |
| RES-09 | TP19 (EFUSE_OVLO) red, TP4 (GND) black | 11.32 | 11.10 to 11.55 kΩ | **Protection is wrong. Do not apply power.** Check R11 and R12 |
| RES-10 | TP1 (VBUS) to C1.1 (VBUS_DAMP) | 1.35 | 1.08 to 1.62 Ω | 2.7: R101 or R102 is open |
| RES-11 | R3.1 (EFUSE_ILM) red, TP4 (GND) black | 3.32 | 3.22 to 3.42 kΩ | R3 wrong: the current limit is wrong |
| RES-12 | TP27 (BL_GATE) red, TP7 (GND) black | 100 | 90 to 103 kΩ | R7 wrong or open: the light could switch on in reset |
| RES-13 | TP28 (BL_DRAIN) red, TP7 (GND) black | open | at least 100 kΩ | Q1 is bridged, wrong or turned |
| RES-14 | R61, R62, R63, R64, each across the part | 130 | 126.1 to 133.9 Ω | Wrong part. 68 Ω would give the display's light too much current |
| RES-15 | TP3 (3V3) red, TP9 (BOOT) black | 5.1 | 4.95 to 5.25 kΩ | R34 |
| RES-16 | TP3 (3V3) red, TP22 (LCD_CS) black | 5.1 | 4.95 to 5.25 kΩ | R35 |
| RES-17 | TP3 (3V3) red; TP37 (KEY_COL0), TP38 (KEY_COL1), TP39 (KEY_COL2), TP40 (KEY_COL3) black, one after another | 2.25 | 2.18 to 2.32 kΩ | 2.2 alone: you are on the switch side. Open: R26 to R29 or R30 to R33 |
| RES-18 | TP33 (KEY_ROW0), TP34 (KEY_ROW1), TP35 (KEY_ROW2), TP36 (KEY_ROW3) red, one after another; TP5 (GND) black | over 50 | at least 10 kΩ | Bridge at U1 or U7 |
| RES-19 | TP20 (LCD_SCLK), TP21 (LCD_MOSI), TP23 (LCD_DC), TP24 (LCD_RES), TP25 (LCD_SDO), TP26 (LCD_TE) red, one after another; TP7 (GND) black | over 50 | at least 10 kΩ | Bridge at J2 or U1 |
| RES-20 | TP29 (I2S_BCLK), TP30 (I2S_LRCLK), TP31 (I2S_DOUT) red, one after another; TP6 (GND) black | over 50 | at least 10 kΩ | Bridge at U5 or U1 |
| RES-21 | TP32 (AMP_SD) red, TP6 (GND) black | TYP 105 | at least 10 kΩ | Bridge at U5. About 5: SD_MODE is shorted to ground behind R8 |
| RES-22 | TP8 (CHIP_PU) red, TP5 (GND) black | over 1 | at least 1 kΩ | Bridge at U1 or U4 |
| RES-23 | TP10 (U0TXD), TP11 (U0RXD) red, one after another; TP5 (GND) black | over 10 | at least 1 kΩ | Bridge at U1 |
| RES-24 | TP12 (USB_DP), TP13 (USB_DN), to each other and each to TP4 (GND) | over 50 | at least 10 kΩ | Bridge at J1, U6 or U1 |
| RES-25 | J3.1 (SPK_P), J3.2 (SPK_N) red, one after another; TP6 (GND) black | over 1 | at least 1 kΩ | Bridge at U5 or J3. J3 is not fitted yet: use its holes |

Now two readings with the diode range. **Only these two.** Never use the diode range between TP2 (5V0) and TP1 (VBUS).

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| RES-26 | TP7 (GND) red, TP28 (BL_DRAIN) black | 0.4 to 0.7 | 0.35 to 1 V | Q1 missing, turned or bridged |
| RES-27 | D1.2 (PWR_LED_A) red, TP5 (GND) black | TYP 1.7 | 1.3 to 2.5 V | Open: D1 is turned round. Many meters make D1 glow. Some cannot show 1.7 V and say "open": then trust the glow, or skip it |

For the pads that have no resistor the "expect" column is a guess. No datasheet gives the resistance of a chip without power.
Compare neighbours: four rows or six display lines should read alike. One that differs is suspect, even inside its limit.

## 2. Two volts, then three volts

U2 stays off under 3.99 V. So at 2 V and 3 V nothing behind it may wake up. A bad solder joint at the input shows here without harm.

1. Solder two wires, AWG 22 or thicker, to TP1 (VBUS) and TP4 (GND). Red to VBUS.
2. Set the bench supply to 2.00 V and its current limit to 50 mA. Output off.
3. Connect the wires. **Check plus and minus with the meter at the pads.** U2 does not survive a swap.
4. Switch the output on. Read the current.
5. Turn the voltage up to 3.00 V. Measure the other three.

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| LOW-01 | Current of the supply on TP1 (VBUS) and TP4 (GND) at 2.00 V | under 0.2 | at most 1 mA | Short or wrong part at the input. Switch off |
| LOW-02 | TP2 (5V0) to TP5 (GND) at 3.00 V | 0 | at most 0.1 V | U2 passes when it should not: wrong part, turned, or bridged |
| LOW-03 | TP18 (EFUSE_EN) to TP4 (GND) at 3.00 V | 0.85 | 0.827 to 0.878 V | R4 or R5 |
| LOW-04 | TP19 (EFUSE_OVLO) to TP4 (GND) at 3.00 V | 0.63 | 0.627 to 0.634 V | R11 or R12. **Do not go higher.** Measure VBUS at the pad again first: 1 % there is 1 % here |

## 3. Five volts

1. Switch the output off. Set 5.00 V and a limit of 250 mA.
2. Put the meter on TP3 (3V3) and TP5 (GND) before you switch on.
3. Switch on. Look at the current first, then at the meter.
4. If the current goes to the limit and stays there, switch off within 2 seconds. Feel for heat with the thermocouple at U2, U3
   and U5.
5. If D1 lights up, go through the table. Set VBUS at the pad to exactly 5.00 V first. The other limits depend on it.

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| PWR-01 | TP1 (VBUS) to TP4 (GND) | 5.00 | 4.98 to 5.02 V | Turn the supply |
| PWR-02 | TP2 (5V0) to TP5 (GND) | 5.00 | 4.90 to 5.02 V | 0: U2 is off. Check PWR-06 and PWR-07. A little low: bad joint at U2 |
| PWR-03 | TP3 (3V3) to TP5 (GND) | 3.192 | 3.135 to 3.239 V | **Over 3.3: switch off now**, the module is in danger: R13, R14 or a bad joint at U3 pin 1. 0: U3 or L1. Unsteady: C3 or C4 |
| PWR-04 | TP8 (CHIP_PU) to TP5 (GND) | as 3V3 | 2.51 to 3.239 V | 0: U4 wrong or turned, or R39 open |
| PWR-05 | TP9 (BOOT) to TP5 (GND) | as 3V3 | 3.035 to 3.239 V | R34, or a bridge at U1 |
| PWR-06 | TP18 (EFUSE_EN) to TP4 (GND) | 1.41 | 1.379 to 1.464 V | R4, R5 or C17. Under 1.23 V U2 may stay off |
| PWR-07 | TP19 (EFUSE_OVLO) to TP4 (GND) | 1.05 | 1.044 to 1.057 V | R11 or R12. Over 1.18 V U2 is locked |
| PWR-08 | TP37 (KEY_COL0), TP38 (KEY_COL1), TP39 (KEY_COL2), TP40 (KEY_COL3) to TP5 (GND) | as 3V3 | 3.035 to 3.239 V | R30 to R33, U8 |
| PWR-09 | TP22 (LCD_CS) to TP7 (GND) | as 3V3 | 3.035 to 3.239 V | R35 |
| PWR-10 | TP27 (BL_GATE) to TP7 (GND) | 0 | at most 0.1 V | R7 open, or a bridge at Q1 |
| PWR-11 | TP32 (AMP_SD) to TP6 (GND) | 0.00 | at most 0.08 V | The amplifier may wake up by itself. Do not connect the speaker |
| PWR-12 | TP14 (CC1), TP15 (CC2) to TP4 (GND) | 0 | at most 0.05 V | Bridge at J1: pin A5 or B5 beside VBUS |
| PWR-13 | TP16 (CC1_SENSE), TP17 (CC2_SENSE) to TP5 (GND) | 0 | at most 0.05 V | Bridge at the module |
| PWR-14 | D1.2 (PWR_LED_A) to TP5 (GND) | TYP 1.7 | 1.3 to 2.5 V | 3.2: D1 open or turned. 0: R9 |
| PWR-15 | Current of the supply on TP1 (VBUS) | TYP under 100 | at most 200 mA | Find what gets warm |
| PWR-16 | TP3 (3V3), scope with ground spring, 20 MHz limit, 20 mV and 1 µs per division, AC | no value on paper | record | More than 50 mV top to bottom deserves a second look at C3, C4 and L1 |

A blank module starts again and again. So the current jumps, and the log repeats. That is normal until the firmware is in.

Now the same from USB:

1. Switch the bench supply off. Take **both** wires off the supply.
2. Plug a USB charger into J1. Not a PC yet.
3. D1 lights up. Measure VBUS. Then measure PWR-03 again.
4. Turn the plug over and do it again.

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| PWR-17 | TP1 (VBUS) to TP4 (GND) | 5.0 | 4.75 to 5.5 V | 0 with a C to C cable, but good with A to C: the charger does not see CC. Check R1, R2, J1 |

## 4. Thresholds

This proves the protection. Do it while there is nothing on the board that could be lost: no speaker, no display.

1. Take the USB cable out. Connect the bench supply to TP1 (VBUS) and TP4 (GND). Limit 250 mA.
2. Put meter 1 on TP1 (VBUS). Use D1 or a second meter on TP2 (5V0) to see when the output comes and goes.
3. Start at 3.50 V. Go up in steps of 0.01 V near the limits. Wait one second at each step.

| ID | How | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| THR-01 | Slowly up from 3.50 V. Note VBUS when 5V0 comes | TP1 (VBUS), TP2 (5V0) | 4.2 | 3.992 to 4.441 V | R4, R5, or U2 is another part |
| THR-02 | Slowly down from 5.00 V. Note VBUS when 5V0 goes | TP1 (VBUS), TP2 (5V0) | 3.8 | 3.626 to 4.055 V | as above |
| THR-03 | Slowly up from 5.00 V. Note VBUS when 5V0 goes. **At 5.90 V stop, whatever happens** | TP1 (VBUS), TP2 (5V0) | 5.73 | 5.592 to 5.878 V | Still on at 5.90 V: turn down at once. The protection does not work. Check R11, R12, U2 |
| THR-05 | Stay there. Read the current | Supply on TP1 (VBUS) | under 1 | at most 5 mA | U2 still passes something |
| THR-04 | Slowly down again. Note VBUS when 5V0 returns | TP1 (VBUS), TP2 (5V0) | 5.22 | 5.086 to 5.361 V | R11, R12 |

Keep the value of THR-03. Tests 2 and 7 in `stress-test.md` need it.

If 5V0 does not return at 5.09 V, go down to 1 V and up again. Then write that down: the lockout should not latch.

## 5. Reset and start

Scope: channel 1 on TP3 (3V3), channel 2 on TP8 (CHIP_PU), both 1 V per division, 50 ms per division, single shot, trigger on
channel 1 rising at 1.5 V. Ground clip on TP5 (GND). Supply 5.00 V, limit 250 mA.

1. Arm the scope. Switch the supply on. Read the time between the two rising edges. That is RST-01.
2. Set 5 ms per division. Move channel 1 to TP2 (5V0), trigger 0.5 V. Switch off, wait 5 seconds, switch on. That is RST-02.
3. Move channel 1 back to TP3 (3V3), 200 µs per division, trigger 1.5 V. Again off and on. That is RST-03.
4. Hold TP8 (CHIP_PU) to TP5 (GND) with tweezers for one second. Let go. That is RST-04. You see it best with the log of
   section 7.

| ID | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| RST-01 | TP3 (3V3) to TP8 (CHIP_PU) | 200 | 130 to 270 ms | U4 is another part |
| RST-02 | TP2 (5V0) | TYP 7 | 4 to 19 ms | Faster: C12 missing or wrong. The start-up current is then too high |
| RST-03 | TP3 (3V3), highest point | 3.2 | at most 3.300 V | C3, C4, or the VOS connection of U3 |
| RST-04 | TP8 (CHIP_PU) to TP5 (GND) | yes | yes | R39, or a bad joint at U1 pin 3 |

A hand scope reads 3 % wrong, which is 0.1 V here. Compare its flat line with the meter and correct for the difference.

## 6. Firmware over USB

What you need: ESP-IDF v6.1.1 in the terminal (`. $IDF_PATH/export.sh`).
`PORT` below is the name of the serial port, often `/dev/ttyACM0` for USB and `/dev/ttyUSB0` for a serial adapter.

**Make a second copy of the repository for the bench.** All commands from here on run in that copy. It will get a test
certificate that must never reach a real device. Never commit or push from it. In the folder that holds `upi-soundbox`:

```sh
git clone upi-soundbox soundbox-bench
```

**Make the identity.** In the folder `backend/`:

```sh
uv sync
cp .env.example .env
uv run soundboxctl merchant add --name "Bench"
uv run soundboxctl device add --merchant 1 --key-out device.key
```

Note the device ID that the last command prints. Below it is `ID`.

**Make the images.** In the folder `firmware/`. `HOST` is the address of your PC in the Wi-Fi network, with `:8443`, for example
`192.168.1.50:8443`. `functional-test.md` section 7 needs it. Give the PC a fixed address in the router.

```sh
mkdir -p local/bench
python3 tools/provision.py dev --id ID --host HOST --key-file ../backend/device.key --out local/bench/nvs.bin
python3 tools/voicepack.py placeholder local/bench/dev.sbvp
python3 tools/voicepack.py verify local/bench/dev.sbvp --quiet
./build.sh dev
```

- `nvs.bin` holds the device key in the clear, and the Wi-Fi password if you gave one. Keep it in `local/`, which git ignores.
- `provision.py` does not overwrite a file. Move the old one away first.
- The amplifier is on GPIO47. `platform/sb_board/include/sb_board.h` must say so (`SB_PIN_AMP_SD_MODE 47`). Firmware from before
  25 December 2026 uses GPIO39: do not flash it.

**Put a blank module into download mode.**

1. Take the bench supply off. Only one source at a time.
2. Connect TP9 (BOOT) to TP5 (GND) with a small clip.
3. Plug the USB cable from the PC into J1.
4. Wait 2 seconds. Take the clip off.
5. Ask the module who it is:

```sh
esptool --chip esp32s3 -p PORT flash-id
```

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| FLS-01 | The log on TP10 (U0TXD) says "waiting for download" (section 7 shows how to see it) | yes | yes | BOOT was not low at the moment of power. Unplug and begin again |
| FLS-02 | "Detected flash size" | 16 | 16 to 16 MB | Another module |
| FLS-03 | The MAC address | write it down | record | |

No port on the PC: turn the plug over. If one side works and the other not, look at J1. If none works, check R19, R20 and U6,
and use section 7.

**Flash everything.**

```sh
./build.sh dev -p PORT flash
esptool --chip esp32s3 -p PORT write-flash 0x11000 local/bench/nvs.bin 0x630000 local/bench/dev.sbvp
./build.sh dev -p PORT monitor
```

1. After the first command unplug the cable, connect BOOT to ground again if the port does not come back, and plug in.
2. After the second command unplug and plug in without the clip. The firmware starts.
3. The monitor ends with Ctrl and ].

Later you do not need the clip. The tool restarts a running board over USB by itself.

## 7. Firmware over the serial line

This way always works, also when USB does not. Try it once now, so that you know it when you need it.

1. Set the adapter to 3.3 V. Measure its TX pin: under 3.4 V.
2. Give the board power first, from a charger on J1 or from the bench supply.
3. Connect ground of the adapter to TP5 (GND).
4. Connect RX of the adapter to TP10 (U0TXD).
5. Connect TX of the adapter to TP11 (U0RXD).
6. **Leave the supply wire of the adapter open.** The pad beside it is marked 3V3 OUT. It is an output.
7. Hold TP9 (BOOT) to TP5 (GND). Touch TP8 (CHIP_PU) to ground for a moment. Then let BOOT go.
8. In `firmware/build/dev`:

```sh
esptool --chip esp32s3 -p PORT --before no-reset --after no-reset write-flash @flash_args
```

9. Touch TP8 (CHIP_PU) to ground for a moment. The firmware starts.
10. Before you switch the board off, take TX off TP11 (U0RXD). Otherwise the adapter feeds the module through its pin.

The log runs on this line at 115200 baud. The same log runs over USB, but USB misses the first lines.

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| FLS-06 | Flashing works over TP10 (U0TXD) and TP11 (U0RXD) with TP9 (BOOT) and TP8 (CHIP_PU) | yes | yes | RX and TX swapped. BOOT not low when CHIP_PU went up |

## 8. The log

A good start looks like this. The times differ. Lines with "stack" and "heap" come every minute.

```text
rst:0x1 (POWERON),boot:0x4 (SPI_FLASH_BOOT)
...
I (222) main: soundbox 0.1.0, last start: power on
W (223) main: DEVELOPMENT BUILD: not for use in a shop
W (355) devkey: DEVELOPMENT: the device key is in NVS, not protected
I (...) panel: panel ID ff ff ff
E (...) app: the display does not answer
I (740) speaker: audio_a: good (0), version 0
I (748) speaker: audio_b: empty (3), version 0
I (781) app: device 6259ebed019355b9, last message 0
I (...) source: USB source class 0 (CC1 0 mV, CC2 0 mV), limited
```

Most lines are copied from a run in the emulator (`../../../firmware/qemu/results/`). The panel and source lines come from the
source code. The number after `boot:` differs with the state of the pins.

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| FLS-04 | The line "soundbox 0.1.0, last start: power on" at TP10 (U0TXD) or over USB | yes | yes | Restarts without end: read the line that begins with "rst:". Measure PWR-03 while it runs |
| FLS-05 | "audio_a: good" | yes | yes | "empty" or "damaged": flash the voice pack again at 0x630000 |

- "the display does not answer" is right, because there is none yet. The firmware also plays an alert tone. You cannot hear it yet.
- "USB source class 0 ... limited" is right on the bench supply. It has no CC level. With a charger another number stands
  there.
- "Storage cannot be read", "Not set up at the factory" or "No device key": `nvs.bin` is missing or was made for another ID. Flash it
  again.

Now go to `assembly.md` section 4.
