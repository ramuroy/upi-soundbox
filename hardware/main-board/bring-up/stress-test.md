# Stress test

The seven tests of section 11 in `../design/architecture.md`, step by step. Do them on **one** board, in this order.

| Order | Test | Can it damage the board? |
|---|---|---|
| 1 | Amplifier quiet in reset | No |
| 2 | Good chargers | No |
| 3 | 3V3 in a Wi-Fi burst | No |
| 4 | Heat | Only if the design is wrong, and slowly |
| 5 | Shorts | Perhaps |
| 7 | Charger that runs away | Yes. By paper the amplifier keeps 26 mV under its limit |
| 6 | Live 20 V plug-in | Yes. By paper U2 keeps 0.1 V under its limit |

**Test 7 comes before test 6,** here and in the design record. The reason: too much in
test 7 hurts the amplifier by a few hundredths of a volt for 50 µs. Too much in test 6 destroys U2, and 21 V may then reach every
part behind it. So the worst comes last.

Test 1 comes early: `functional-test.md` section 5 sends you here for it. Tests 2 to 5 need a board that passed all of
`functional-test.md`. Before test 5 save everything you want to know from this board.

## Before you start

**The bench CC resistor.** A bench supply gives no CC level. The firmware then allows 25 % light, 40 % volume and 13 dBm of Wi-Fi.
"Full load" is not full load. So put 10 kΩ from TP1 (VBUS) to TP14 (CC1) in tests 1 to 5 whenever the bench supply feeds the board.
**Take it off for tests 6 and 7.**

**Full load without a bench command.** The firmware has no load mode. This is the nearest you get:

1. Make a second shop whose sales stay open for one hour, and an identity in it, in `backend/`:

```sh
uv run soundboxctl merchant add --name "Load" --ttl 3600
uv run soundboxctl device add --merchant 2 --key-out load.key
```

2. Make its image and flash it, in `firmware/`. `ID2` is the new device ID, `HOST` as before:

```sh
python3 tools/provision.py dev --id ID2 --host HOST --key-file ../backend/load.key --ssid NETWORK --password PASSWORD --out local/bench/load.bin
esptool --chip esp32s3 -p PORT write-flash 0x11000 local/bench/load.bin
```

3. Volume 100. Make one sale of 99999.99 and pay it (`functional-test.md` section 9). Its announcement is long. Repeat says it again.
4. Start a second sale and leave its QR on the screen. The light stays at 100 % for an hour.
5. Make the radio work, from the PC, with the terminal's address:

```sh
sudo ping -f -s 1400 192.168.1.77
```

6. Press Repeat each time it stops speaking. For long tests let a small reed relay do it: contact from TP36 (KEY_ROW3) to
   TP39 (KEY_COL2), closed for 0.2 s every few seconds.

Speech has pauses. Its average power is lower than the 1.49 W in the budget. Test 4 makes up for that with resistors.

**Scope.** A hand scope is allowed to be 3 % wrong. That is 0.1 V at 3.2 V and 0.8 V at 28 V, more than the margins here. In each
test you compare its flat line with the meter first and work with the difference.

## Test 1. Amplifier quiet in reset

AMP_SD must stay under 0.08 V until the firmware wants to speak. Do this test **before** the speaker is used for the first time.

Do steps 1 to 3 first **without** the speaker. If they pass, switch off, plug the speaker in and do them again. Now listen as well.

Set-up: bench supply 5.00 V, limit 0.5 A, bench CC resistor. Speaker near your ear. Quiet room. Scope channel 1 on
TP32 (AMP_SD), 50 mV per division, ground on TP6 (GND). Channel 2 1 V per division. 200 ms per division, single shot.

1. Channel 2 on TP3 (3V3), trigger rising at 1 V. Switch the supply on. Read the highest value of channel 1 until the firmware runs,
   about one second. Listen for a click. Do this 5 times. That is ST1-01.
2. Channel 2 on TP8 (CHIP_PU), trigger rising at 1 V. Hold TP8 (CHIP_PU) to TP5 (GND) for 2 seconds. Let go. Read channel 1.
   Listen. Do this 5 times. That is ST1-02.
3. Hold TP9 (BOOT) to TP5 (GND) with a clip. Do step 2 again. The module now waits for a download. AMP_SD must stay low for as long as it
   waits: watch for 10 seconds. That is ST1-03. Take the clip off.
4. Press a volume key in the menu. Now AMP_SD goes high. This shows that you look at the right pad.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST1-01 | From power-on | TP32 (AMP_SD), TP3 (3V3) | 0.00 | at most 0.08 V | Short spikes under 1 µs at the edges are pickup of the probe: use the ground spring |
| ST1-02 | CHIP_PU low, then high | TP32 (AMP_SD), TP8 (CHIP_PU) | 0.00 | at most 0.08 V | Old firmware, or R8, or U5 |
| ST1-03 | The same with BOOT low | TP32 (AMP_SD), TP8 (CHIP_PU), TP9 (BOOT) | 0.00 | at most 0.08 V | as above |
| ST1-04 | No click | LS1 | yes | yes | Write down at which moment it clicks |

## Test 2. Good chargers

A legal charger may give up to 5.5 V. The terminal must start each time and never drop out.

Set-up: bench supply, limit 3 A, on the USB-C plug with screw terminals: VBUS, GND, and 10 kΩ from VBUS to CC. **Take the bench CC resistor
off the board**, it is in the plug now. Use the 1 m cable if your plug is a socket at the end of a cable. Set the voltage with the meter
at TP1 (VBUS) while the terminal runs.

1. Set 5.25 V. Plug in, wait until the idle screen stands there, unplug, wait 5 seconds. 50 times. Count the good starts. That is ST2-01.
2. Set 5.50 V. The same 50 times. That is ST2-02.
3. Set 5.25 V. Full load as described above.
4. In the middle of the loudest word, touch TP8 (CHIP_PU) to TP5 (GND). The sound, the light and the radio stop at once. That is
   the hardest load stop there is without a bench command.
5. Look at D1. It must stay on. D1 off means that U2 switched off: a drop-out. 20 times. That is ST2-03.
6. Compare THR-03 of this board with ST2-04.
7. Set 5.50 V. Do steps 3 to 5 again. That is ST2-05.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST2-01 | Good starts at 5.25 V | J1 | 50 | at least 50 starts | Scope on TP19 (EFUSE_OVLO): does it pass 1.18 V at plug-in? Then C13 or R11, R12 |
| ST2-02 | Good starts at 5.50 V | J1 | 50 | at least 50 starts | as above |
| ST2-03 | Drop-outs at 5.25 V | TP2 (5V0), TP8 (CHIP_PU) | 0 | at most 0 drops | as above |
| ST2-04 | THR-03 of this board | TP1 (VBUS) | 5.73 | at least 5.632 V | A lower value is a good board, but ST2-05 proves nothing on it |
| ST2-05 | Drop-outs at 5.50 V | TP2 (5V0), TP8 (CHIP_PU) | 0 | at most 0 drops | See below |

**Why ST2-04.** The design record asks for "never drops out" at 5.5 V. Its own budget says that a sudden load stop at exactly 5.5 V, on a
long cable, lifts the lockout pin to 1.1907 V. The lowest lockout level is 1.183 V. So a good board at the lower end may drop out
there. That equals a steady 5.632 V. Above it the board must pass. Below it write the number of drop-outs down and go on. After such a
drop-out the terminal comes back when you unplug it.

## Test 3. 3V3 in a Wi-Fi burst

Set-up: bench supply 5.00 V, limit 2 A, bench CC resistor. Scope on TP3 (3V3) with the ground spring on TP5 (GND). A long ground lead shows
spikes that are not there. Bandwidth limit 20 MHz.

1. Terminal idle. Meter on TP3 (3V3). Write the value down.
2. Full load as described above.
3. Read the meter again. That is ST3-01.
4. Scope: AC coupling, 20 mV and 100 µs per division. Let it collect for 5 minutes with infinite persistence.
5. Read how far the trace goes below and above its middle.
6. Lowest point = meter minus the way down. That is ST3-02. Highest point = meter plus the way up. That is ST3-03.
7. The same at 4.75 V at TP1 (VBUS), the lowest voltage a good charger gives.
8. The same with the 500 mA source and the A to C cable. Write down restarts. None should happen, but the design record does not
   promise it.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST3-01 | 3V3, meter | TP3 (3V3) | 3.19 | 3.135 to 3.239 V | U3 near its limit, or a bad joint |
| ST3-02 | Lowest point | TP3 (3V3) | TYP 3.15 | at least 3.04 V | C3, C4: too small, cracked. Under 2.99 V the module restarts |
| ST3-03 | Highest point | TP3 (3V3) | TYP 3.24 | at most 3.30 V | as above. The display stands 3.3 V |

A restart by low voltage shows as "last start: power on" in the log, not as "restart by low voltage". U4 acts first, at 2.87 to
2.99 V, and it looks like a new power-on. The detector inside the module acts at about 2.44 V.

## Test 4. Heat

No case has been printed yet. Use a closed plastic box of about 210 x 100 x 60 mm without holes. The case in `../../../case/` is about this
size and has vents, so the box should be the harder test. That is a judgement, not a measurement: do the test again in the real case.
Do it in the warmest room you expect, and write the room's temperature down.

Set-up: glue a thermocouple on top of U2 and one on U3 with a spot of heat-conducting glue. Not silicone. Bench supply 5.00 V, limit 2 A,
bench CC resistor. Lead the wires out through a gap and close it with tape.

Part A, real use:

1. Full load as described above, with the relay.
2. Close the box. Write both temperatures down every 5 minutes for one hour.
3. Read them at the end. Look at the QR: no wrong dots, no stripes. Look at the log: no restart.

Part B, the worst average of the budget. Speech does not reach it, so resistors take the rest:

4. Solder 10 Ω 5 W from TP3 (3V3) to TP5 (GND), and 15 Ω 5 W from TP2 (5V0) to TP6 (GND). Lay both **outside** the box, on a
   tile. They get hot. You take current out of these pads. You never feed them.
5. Stop the relay and the ping. Leave the QR on the screen.
6. Read the current of the supply. If it is not near 0.83 A, change the 15 Ω resistor until it is.
7. Close the box for one hour. Read the temperatures.

**Stop at once at 105 °C.** Take the resistors off afterwards.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST4-01 | U2, part A | U2 | no value on paper | at most 105 °C | Solder under U2, heat vias |
| ST4-02 | U3, part A | U3 | no value on paper | at most 105 °C | Solder at U3, L1 |
| ST4-03 | Picture and log | DS1, log | yes | yes | Wrong dots: 40 MHz is too fast for this cable. Try 26.7 MHz in `sb_board.h` |
| ST4-04 | Current, part B | TP1 (VBUS) | 0.83 | 0.75 to 0.95 A | Another resistor |
| ST4-05 | U2, part B | U2 | under 70 | at most 105 °C | as ST4-01 |
| ST4-06 | U3, part B | U3 | no value on paper | at most 105 °C | as ST4-02 |

## Test 5. Shorts

Safety glasses on. The speaker and the display stay connected. The PC and the serial adapter do **not**.

Set-up: a push button for 5 A with two thick, short wires. Strong source: the 3 A charger with a C to C cable, or the
bench supply with a limit of 3 A. Weak source: a 5 V charger of 1 A or less, or the bench supply with a limit of 0.5 A. **Never a PC.**

To see the current you need a shunt: 0.1 Ω in the minus wire of the bench supply. Scope ground on TP4 (GND), tip on the supply side of
the shunt. 0.1 V is 1 A, upside down. Channel 2 on TP2 (5V0).

1. Strong source. Button from TP2 (5V0) to TP5 (GND). Terminal on. Scope 2 ms per division, single shot, trigger on channel 2
   falling at 3 V.
2. Press for one second. Let go.
3. Read the current after the first millisecond (ST5-01) and the time until it is zero (ST5-02). The first microseconds are higher. The
   maker gives only a typical time for them.
4. D1 is off and stays off. That is right: U2 has latched.
5. Measure U2, U3 and L1 with the thermocouple, at once.
6. Unplug. Wait 5 seconds. Plug in. The terminal starts. That is ST5-03.
7. Move the button to TP3 (3V3) and TP5 (GND). Press for one second. Now U3 limits the current, and U2 may stay on. The terminal may start by
   itself after you let go. Unplug for 5 seconds all the same. That is ST5-04.
8. Weak source. Steps 1 to 6 again. D1 may blink: the source sags, U2 switches off and tries again. That is right too. That is
   ST5-05, and with TP3 (3V3) ST5-06.
9. Measure PWR-02 and PWR-03 again.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST5-01 | Current in the short, strong source | TP2 (5V0) | 1.7 | 1.50 to 1.98 A | R3. Lower: the source gives up first |
| ST5-02 | Until it switches off | TP2 (5V0) | 4 to 13 | at most 12.8 ms | Sooner than 4 ms is fine: U2 got too hot and stopped. Later: C14 |
| ST5-03 | Strong, 5V0 | TP2 (5V0) | yes | yes | Starts by itself without unplugging: U2 is the type that retries |
| ST5-04 | Strong, 3V3 | TP3 (3V3) | yes | yes | U3 |
| ST5-05 | Weak, 5V0 | TP2 (5V0) | yes | yes | Wait longer than 5 s and write down how long |
| ST5-06 | Weak, 3V3 | TP3 (3V3) | yes | yes | as above |
| ST5-07 | Hottest part | U2, U3, L1 | under 60 | at most 105 °C | Do not go on |

Never short VBUS itself at J1 or TP1 (VBUS). It may fall faster than U2 allows (10 V per µs). The design record does not cover it.

## Test 7. Charger that runs away

**From here on the board may die.** Take the bench CC resistor off. Take the display and the serial adapter off. Leave the speaker plugged in: it
shows at once whether U5 still lives.

The question: when the input climbs from 5 V upwards, does 5V0 stay under 6.0 V until U2 cuts it off? U2 acts about 48 µs after its level.

A hand-operated supply cannot climb at 1 V per ms. This set-up can. It is calculated and has not been tried:

```text
supply A, 5.4 V, 1 A ──►|── (3 A Schottky) ──┬──────────────► TP1 (VBUS)
                                             │
supply B ── toggle switch ── 2.2 Ω 5 W ──────┤
                                             │
                                  470 µF 35 V + to this point, − to TP4 (GND)
both minus wires to TP4 (GND)
```

First without the terminal:

1. Put 15 Ω 5 W from the capacitor's plus to its minus. **It stays there for the whole test.** It loads the set-up while the terminal,
   without its display, draws little. Without it the slope with the terminal would be up to 2.7 V per ms instead of 2.0, and a good
   amplifier could see more than 6.0 V.
2. Set supply A so that the meter shows 5.00 V on the capacitor.
3. Set supply B to 7.6 V, limit 3 A. Switch open.
4. Scope on the capacitor: 0.5 V and 200 µs per division, single shot, trigger rising at 5.3 V.
5. Close the switch. Read the slope between 5.6 V and 5.9 V. Change supply B until it is 1.0 V per ms. That is ST7-01.
6. Do the same for 2.0 V per ms. Begin at 8.6 V. That is ST7-03. Write both voltages down.

Then with the terminal:

7. Leave the 15 Ω where it is. Connect the capacitor to TP1 (VBUS) and TP4 (GND) with short wires.
8. Scope channel 1 on TP2 (5V0), ground spring on TP6 (GND). Channel 2 on TP1 (VBUS). Same settings.
9. Switch supply A on. The terminal runs. Compare the flat line of channel 1 with the meter at TP2 (5V0). Write the difference down.
10. Supply B at the voltage for 1 V per ms. Close the switch. 5V0 climbs, stops and falls. Read its highest point and correct it. That is
    ST7-02. Read the slope of channel 2 too. The terminal makes it a little slower than on the dummy load. Write the real slope down.
11. Open the switch. Switch supply A off. Wait 5 seconds. Switch it on. The terminal must start and play its alert tone. It does that because the
    display is missing.
12. Three times in all. Then compare with the table. Only if all is well go on with 2 V per ms. That is ST7-04.
13. ST7-05 = highest point minus THR-03 of this board.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST7-01 | Slow slope | dummy load | 1.0 | 0.9 to 1.1 V/ms | Supply B |
| ST7-02 | 5V0, slow slope | TP2 (5V0) | 5.64 to 5.93 | at most 6.0 V | **Stop.** Do not do the fast slope |
| ST7-03 | Fast slope | dummy load | 2.0 | 1.8 to 2.2 V/ms | Supply B |
| ST7-04 | 5V0, fast slope | TP2 (5V0) | 5.69 to 5.97 | at most 6.0 V | C13 too large, or R11, R12 |
| ST7-05 | Rise over THR-03, fast slope | TP2 (5V0) | under 96 | at most 126 mV | U2 is slower than its typical 1.2 µs, or C13 is wrong |

The margin on paper is 26 mV on a board with the highest lockout level. A scope alone cannot see that. ST7-05 can: it needs only the
difference over a step of one volt.

Switch both supplies off and wait 5 seconds. The 15 Ω empties the capacitor. Then take the wires off.

## Test 6. Live 20 V plug-in

A broken charger puts 20 V on the cable before the plug goes in. The cable then rings, and VBUS jumps higher than the source.

**Take off:** bench CC resistor, display, speaker, serial adapter, PC. **Safety glasses on.** Keep your face away from C1.

Set-up: bench supply with 470 µF 35 V across its output. From there the cable to J1. VBUS and GND are live, CC is open. Scope channel 1 at
C11.1 (VBUS) with the ground spring on C11.2 (GND), 10x probe, full bandwidth, 5 V and 5 µs per division, single shot, trigger rising at
4 V.

First the scope:

1. Set 21.0 V with the meter. **Cable not plugged in.** Read the scope on the live end of the cable. Correct for the difference. After that it
   must be within 0.2 V. That is ST6-01. Turn the supply down to 9.0 V.

Then 9 V:

2. Channel 2 on TP18 (EFUSE_EN), ground on TP4 (GND).
3. Plug the 0.3 m cable into J1 with a quick, straight push. Read the highest point of VBUS. Unplug. Wait 5 seconds. 10 times.
4. Move channel 2 to TP2 (5V0). 10 more times. 5V0 must not move.
5. The same with the 1 m, the 2 m and the 3 m cable.
6. If one value is over its limit, stop.

Then 12 V: steps 2 to 6 again. For **each cable** divide the highest value by 12.0. That is ST6-04.

**Go or no-go.** A cable may go to 21 V only if its number is 1.22 or less. Over it, the model says that 21 V may pass 27.5 V. Write that cable
down as "not proven" and do not use it at 21 V. With the 3 m cable this can happen on a good board: the design record is just as close.

Then 21 V, only 21.0 V and not more. Shortest cable first:

7. Steps 2 to 4 again.
8. Look at each picture before you plug in again. **Stop at 27.5 V.** Do not wait for 28.
9. Next longer cable, if it is allowed.

At the end:

10. Supply to 5.00 V. Measure PWR-01 to PWR-07 again, and THR-03 with its limit of 5.90 V. Fit display and speaker with the power off. Make one sale.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ST6-01 | Scope against meter, 21.0 V | TP1 (VBUS) or the end of the cable | 21.0 | 20.8 to 21.2 V | Adjust the probe. Do not go on without this |
| ST6-02 | VBUS peak at 9 V | C11.1 (VBUS) | 9.5 to 12.0 | at most 12.0 V | R101, R102 or C1: measure RES-10 |
| ST6-03 | VBUS peak at 12 V | C11.1 (VBUS) | 12.6 to 16.0 | at most 16.0 V | as above |
| ST6-04 | Peak at 12 V divided by 12.0 | calculation | 1.05 to 1.20 | at most 1.22 ratio | This cable does not go to 21 V |
| ST6-05 | VBUS peak at 21 V | C11.1 (VBUS) | 22 to 27 | at most 28.0 V | **Stop at 27.5 V** |
| ST6-06 | EFUSE_EN at 21 V | TP18 (EFUSE_EN) | 6.0 | at most 6.5 V | C17, R4, R5 |
| ST6-07 | 5V0 at 9, 12 and 21 V | TP2 (5V0) | 0 | at most 0.3 V | **Stop.** The lockout came too late |
| ST6-08 | Works afterwards | TP1 (VBUS), TP2 (5V0), TP3 (3V3), TP8 (CHIP_PU), TP9 (BOOT), TP18 (EFUSE_EN), TP19 (EFUSE_OVLO) | yes | yes | U2 is damaged. Do not repair this board for a customer |

This board is now a test board. Mark it. Do not give it to a shop, even if it works.

## What these tests do not cover

Static discharge into VBUS, the shell and the keys; mains surge; radio emission; a dead short of VBUS at J1; 20 V on D+ or D− from a damaged
plug; a stalled speaker coil with direct current. The design record names them in section 10. They need a laboratory or are not closed.
