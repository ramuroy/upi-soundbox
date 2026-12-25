# Functional test

Before you start: `first-power.md` is done, and switches, speaker lead, display and key tops are fitted (`assembly.md`
sections 4 to 8). The speaker lead is **not** plugged into J3 yet.

Commands run in the bench copy of the repository, in `backend/` or `firmware/` as each step says. The open terminals stay open.
Names in capitals are yours to fill in: `ID` the device ID, `PORT` the serial port, `192.168.1.50` the address of your PC.

## 1. Keys without power

Everything is unplugged. Hold a key down. Measure between its two pads.

| ID | Switch | Key | Where | Expect | Limits | Colour |
|---|---|---|---|---|---|---|
| KEY-01 | SW1 | 1 | TP33 (KEY_ROW0) to TP37 (KEY_COL0) | 100 | 96.8 to 103.8 Ω | black |
| KEY-02 | SW2 | 2 | TP33 (KEY_ROW0) to TP38 (KEY_COL1) | 100 | 96.8 to 103.8 Ω | black |
| KEY-03 | SW3 | 3 | TP33 (KEY_ROW0) to TP39 (KEY_COL2) | 100 | 96.8 to 103.8 Ω | black |
| KEY-04 | SW4 | Clear | TP33 (KEY_ROW0) to TP40 (KEY_COL3) | 100 | 96.8 to 103.8 Ω | yellow |
| KEY-05 | SW5 | 4 | TP34 (KEY_ROW1) to TP37 (KEY_COL0) | 100 | 96.8 to 103.8 Ω | black |
| KEY-06 | SW6 | 5 | TP34 (KEY_ROW1) to TP38 (KEY_COL1) | 100 | 96.8 to 103.8 Ω | black |
| KEY-07 | SW7 | 6 | TP34 (KEY_ROW1) to TP39 (KEY_COL2) | 100 | 96.8 to 103.8 Ω | black |
| KEY-08 | SW8 | Cancel | TP34 (KEY_ROW1) to TP40 (KEY_COL3) | 100 | 96.8 to 103.8 Ω | red |
| KEY-09 | SW9 | 7 | TP35 (KEY_ROW2) to TP37 (KEY_COL0) | 100 | 96.8 to 103.8 Ω | black |
| KEY-10 | SW10 | 8 | TP35 (KEY_ROW2) to TP38 (KEY_COL1) | 100 | 96.8 to 103.8 Ω | black |
| KEY-11 | SW11 | 9 | TP35 (KEY_ROW2) to TP39 (KEY_COL2) | 100 | 96.8 to 103.8 Ω | black |
| KEY-12 | SW12 | Menu | TP35 (KEY_ROW2) to TP40 (KEY_COL3) | 100 | 96.8 to 103.8 Ω | black |
| KEY-13 | SW13 | . | TP36 (KEY_ROW3) to TP37 (KEY_COL0) | 100 | 96.8 to 103.8 Ω | black |
| KEY-14 | SW14 | 0 | TP36 (KEY_ROW3) to TP38 (KEY_COL1) | 100 | 96.8 to 103.8 Ω | black |
| KEY-15 | SW15 | Repeat | TP36 (KEY_ROW3) to TP39 (KEY_COL2) | 100 | 96.8 to 103.8 Ω | black |
| KEY-16 | SW16 | Enter | TP36 (KEY_ROW3) to TP40 (KEY_COL3) | 100 | 96.8 to 103.8 Ω | green |

- A whole row or column is open: R22 to R25 for rows, R26 to R29 for columns.
- One key is open: its switch, or its solder joints.
- 100 Ω without a key held: a switch is stuck or a bridge is there. Find it before you go on.

## 2. Display

1. Set the bench supply to 5.00 V and 0.5 A. Connect it to TP1 (VBUS) and TP4 (GND). No USB cable.
2. Connect the serial adapter for the log: its ground to TP5 (GND), its RX to TP10 (U0TXD). Leave its TX and its supply wire open. Then
   you may switch the board off and on as you like.
3. Open the log: `./build.sh dev -p PORT monitor`.
4. Switch the board off and on. The log runs. The display lights up weakly after about half a second.

The light is weak because the bench supply has no CC level. The firmware then allows 25 % light and 40 % volume. The screen shows
"Use a 5 V USB-C adapter for full volume". That is right.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| PNL-01 | Panel ID in the log | log | TYP 85 85 52 | yes | ff ff ff with a good picture: the line LCD_SDO, TP25 (LCD_SDO). ff ff ff and no picture: the cable. 00 00 00: a bridge |
| PNL-02 | Upright, not mirrored | DS1 | yes | yes | Firmware only: the value MADCTL in `firmware/platform/sb_screen/sb_panel.c` |
| PNL-03 | The band "DEV BUILD: KEY NOT PROTECTED" is red | DS1 | yes | yes | Blue instead of red, or a negative picture: a setting in the same file |

Any ID passes except all 00 and all ff. The maker of the panel does not say what it stores there.

Black screen, but light: check TP24 (LCD_RES), TP20 (LCD_SCLK), TP21 (LCD_MOSI) and TP23 (LCD_DC) with the scope while you press
a key. Each must move between 0 V and 3.2 V. No light: go to section 3.

## 3. Backlight

1. Scope on TP27 (BL_GATE), ground on TP7 (GND). 1 V and 10 µs per division.
2. Read frequency, share of time high, and the high level.
3. Now play a strong charger: hold or solder a 10 kΩ resistor from TP1 (VBUS) to TP14 (CC1). **Only up to 5.50 V.**
4. After 0.2 seconds the light goes to 100 %. TP27 (BL_GATE) stays high.
5. Measure the voltage across R61, then R62, R63, R64. Press a key every 30 seconds: without a key the light falls to 30 % after one
   minute.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| PNL-04 | PWM frequency | TP27 (BL_GATE) | 25.0 | 24.5 to 25.5 kHz | Firmware |
| PNL-05 | Time high, without the resistor | TP27 (BL_GATE) | 25 | 23 to 27 % | 30 % of 25 %: press a key first |
| PNL-06 | High level | TP27 (BL_GATE) | 3.1 | at least 2.297 V | R38, or a load on the pin |
| PNL-07 | Across each part, light at 100 % | R61, R62, R63, R64 | 1.9 | 1.4 to 3.1 V | 0 on one: that LED line is open, check J2. The four should be within 0.3 V of each other |

Voltage divided by 130 Ω is the current in that line. Four times 15 mA is right. The four together must stay under 124 mA.

The 10 kΩ resistor is called the **bench CC resistor** from here on. Mark it with a red flag. Take it off before anything over 5.50 V.

## 4. Keys with power

There is no key test in the firmware. The amount screen does the job.

1. Press each key once and compare with this table.
2. Scope on TP37 (KEY_COL0), 1 V and 2 ms per division. Hold key 1. Read the lowest level. Do the same with the other three columns.
3. Clear the amount. Hold 1, 2 and 4 together. Then press 5 as well. The screen must not show a digit that you did not press.
   A real 5 may stay out: the firmware refuses a key that could be a phantom.

| Key | What the screen does |
|---|---|
| 1 to 9, 0 | The digit appears in the amount |
| . | A point, then at most two digits |
| Clear | Takes the last digit away. Held: takes one after another |
| Cancel | Clears the amount, or leaves a menu page |
| Menu | Opens and closes the menu |
| Repeat | Says the last announcement again. Silent if there was none since the start |
| Enter | "Enter an amount" while it is 0 |

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| KEY-17 | Low level of the column | TP37 (KEY_COL0), TP38 (KEY_COL1), TP39 (KEY_COL2), TP40 (KEY_COL3) | under 0.2 | at most 0.403 V | R22 to R29 too high, or a bad contact |
| KEY-18 | Each key does its own job | DS1 | yes | yes | Compare with section 1 |
| KEY-19 | No phantom digit | DS1 | yes | yes | Write down which keys. Firmware |

"A key is stuck" on the screen: a key was down for 10 seconds.

## 5. Sound

Do test 1 of `stress-test.md` first. It proves that the amplifier is silent in reset. Then:

1. Switch off. Plug the speaker into J3. Lay the speaker on foam, not on its cone, and away from the antenna.
2. Bench supply 5.00 V, limit 1.5 A. Bench CC resistor on.
3. Switch on. Menu, 1 opens the volume page. Key 2 is louder, key 8 is quieter. Each press plays a short tone.
4. Go to 10, then 50, then 100. Listen for buzzing and clicks.
5. Scope on the three pads of the table while the terminal is quiet, then while it plays.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| SND-01 | Bit clock, runs always | TP29 (I2S_BCLK) | 512 | 507 to 517 kHz | Firmware |
| SND-02 | Word clock, runs always | TP30 (I2S_LRCLK) | 16.0 | 15.8 to 16.2 kHz | Firmware |
| SND-03 | Amplifier on while it plays | TP32 (AMP_SD) | 3.1 | at least 2.51 V | Always 0: old firmware with GPIO39 |
| SND-04 | Amplifier off between sounds | TP32 (AMP_SD) | 0.00 | at most 0.08 V | The amplifier hums or clicks |
| SND-05 | Three volumes, clean | LS1 | yes | yes | Scratching: loose part near the speaker, or a bad joint at J3. No sound: J3.1 (SPK_P), J3.2 (SPK_N), U5 |

SND-06 comes in section 9. It needs an announcement.

## 6. USB source detection

The firmware reads what the charger promises on the CC pins. It measures half the voltage and prints the full one.

| Source | How to get it for sure | Log says |
|---|---|---|
| 500 mA | Any charger with a USB-A socket and an A to C cable | `USB source class 1 (CC1 ... mV, CC2 ... mV), limited` |
| 1.5 A | A 1.5 A USB-C charger. They are rare | `USB source class 2` |
| 3 A | A USB-C charger that says "5 V 3 A", with a C to C cable | `USB source class 3` |

An A to C cable always promises 500 mA, whatever the charger can do.

1. Take the bench supply and the bench CC resistor off. The serial adapter stays for the log.
2. Plug the first source into J1.
3. Measure TP14 (CC1) and TP15 (CC2). One has a level: that pin is in use. Then measure its sense pad.
4. Read the class in the log. Menu, 4 shows it as "USB power".
5. Turn the plug over. The other CC pin takes over.
6. Do the same with the other two sources.

| ID | Source | Where | Expect | Limits |
|---|---|---|---|---|
| CCD-01 | 500 mA | TP14 (CC1) or TP15 (CC2), the one in use | 0.40 | 0.25 to 0.61 V |
| CCD-02 | 500 mA | TP16 (CC1_SENSE) or TP17 (CC2_SENSE) | 0.20 | 0.122 to 0.310 V |
| CCD-03 | 1.5 A | TP14 (CC1) or TP15 (CC2), the one in use | 0.90 | 0.70 to 1.16 V |
| CCD-04 | 1.5 A | TP16 (CC1_SENSE) or TP17 (CC2_SENSE) | 0.45 | 0.343 to 0.589 V |
| CCD-05 | 3 A | TP14 (CC1) or TP15 (CC2), the one in use | 1.64 | 1.31 to 2.04 V |
| CCD-06 | 3 A | TP16 (CC1_SENSE) or TP17 (CC2_SENSE) | 0.82 | 0.641 to 1.036 V |
| CCD-07 | all | TP15 (CC2) or TP14 (CC1), the one **not** in use | 0 | at most 0.2 V |
| CCD-08 | all | log: the right class each time | 1, 2, 3 | yes |
| CCD-09 | all | J1: the same with the plug turned over | yes | yes |

- A level outside its band on one charger only: the charger is at fault. Try another.
- Both pins have a level: a wrong cable, or a bridge between CC1 and CC2 at J1.
- Pads right, log wrong: write down the CC value from the log and the one from the meter. The decision point is 328 mV at the
  sense pad, with 15 mV of doubt.

**Without a 1.5 A charger** use the bench supply at 5.00 V and a resistor from TP1 (VBUS) to TP14 (CC1). Never over 5.50 V.

| Resistor | CC1 should be | Class |
|---|---|---|
| 56 kΩ | 0.38 to 0.44 V | 1 |
| 22 kΩ | 0.86 to 0.99 V | 2 |
| 10 kΩ | 1.57 to 1.76 V | 3 |

**How fast does it react?** Bench supply, bench CC resistor on, light at 100 %. Scope channel 1 on TP14 (CC1), trigger falling at 1 V,
single shot, 20 ms per division. Channel 2 on TP27 (BL_GATE). Pull the resistor off. Read the time until channel 2 begins to
switch.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| CCD-10 | 10 kΩ on, 5.00 V | TP14 (CC1), TP1 (VBUS) | 1.66 | 1.567 to 1.758 V | R1, R15, R17 |
| CCD-11 | Loss of CC to lower light | TP14 (CC1), TP27 (BL_GATE) | 20 | at most 60 ms | Firmware |

## 7. A server on your bench

The terminal talks only over TLS, and only to a server whose certificate comes from an authority in `firmware/certs/roots.pem`.
The backend on your PC speaks plain HTTP. **So the two cannot talk as they are.** There are two ways.

**Way A, no change in the firmware.** Run the backend on a public address with a certificate of Let's Encrypt or Google Trust
Services (`../../../docs/research/backend-hosting.md`). Then `HOST` is that name, without a port. Skip to section 8.

**Way B, everything on your PC.** You add your own test authority to the bench copy. The PC side (backend, `ncat`, certificate) has been
tried with the simulated terminal of the backend, with Python's strict certificate check switched off. **It has not been tried with the
firmware or a board.**

1. Make the certificate, in `firmware/` of the bench copy, with the address of your PC:

```sh
python3 -c "import sys; sys.path.insert(0, 'qemu'); import run; run.make_certs('local/bench', '192.168.1.50')"
cat local/bench/ca.pem >> certs/roots.pem
./build.sh dev -p PORT flash
```

   The first line needs the Python of ESP-IDF. It makes a new authority each time, so run it once only. It is valid for a year.

2. Start the backend, in `backend/`:

```sh
uv run soundbox-server
```

3. Put TLS in front of it, in `firmware/`, in another terminal:

```sh
ncat --listen --keep-open --ssl --ssl-cert local/bench/server.pem --ssl-key local/bench/server.key --sh-exec "ncat 127.0.0.1 8000" 192.168.1.50 8443
```

4. Let the port 8443 through the firewall of the PC, for your own network only.
5. Check it from the PC:

```sh
curl --cacert local/bench/ca.pem https://192.168.1.50:8443/healthz
```

   The answer is `{"status":"ok"}`.

**Never flash this build into a device that leaves the bench,** and never commit `certs/roots.pem` of the bench copy. Whoever has the
test authority's files could play the server.

## 8. Wi-Fi

The terminal uses 2.4 GHz only. PC and terminal must be in the same network, and the access point must let its clients talk to each
other.

1. Start the terminal. Without a stored network it opens its own set-up and shows a QR.
2. Scan the QR with a phone. The phone joins `soundbox-` and the last four characters of the device ID.
3. Scan the second QR, or open `http://192.168.4.1/` on the phone.
4. Choose your network, type its password, send the form.
5. Watch the log: "network is up", then "connection 1: connecting", then "READY: the server is verified".
6. The set-up screen goes away. The name of the shop, "Bench", stands at the top.
7. Menu, 4 shows the signal in dBm. Write it down at 5 m from the access point.
8. Find the terminal's address in the log line that contains "sta ip". Then, from the PC:

```sh
ping -i 0.02 -c 1000 -s 1400 192.168.1.77
```

9. Now a false server. Stop `ncat`. Start it again with `wrong-name.pem` and `wrong-name.key` in place of `server.pem` and
   `server.key`. The screen must say "Server not verified". Then start the right one again.

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| NET-01 | Set-up network and page | yes | yes | No network on the phone: antenna, or metal near it |
| NET-02 | "network is up" | yes | yes | "Wrong Wi-Fi password" or "Network not found" stands on the screen |
| NET-03 | Signal at 5 m | no value on paper | record | Compare with a bare ESP32-S3 module at the same place |
| NET-04 | "READY: the server is verified" | yes | yes | "Server not verified": certificate, address, or clock. "Device not registered": ID or key |
| NET-05 | A wrong certificate is refused | yes | yes | **Stop.** This is a security fault |
| NET-06 | Pings lost | 0 | at most 2 % | Antenna, distance, busy channel |

The certificate check needs a clock. The terminal asks the internet for the time. Without internet it starts from the day of the build.

## 9. A full sale

1. Bench supply 5.00 V, limit 1.5 A, bench CC resistor on. Volume 100.
2. Type 1 2 5 . 5 0 and press Enter. "Getting QR..." appears, then the QR and "Scan & Pay with any UPI app".
3. Point two different phones at it. The camera shows a text that begins with `upi://pay`. It cannot be paid: the payee does not
   exist.
4. Find the sale, in `backend/`:

```sh
uv run soundboxctl sale list --limit 1
```

5. The first column looks like `s_01MANHB9MBN7NGCRVHBZ2WPQZF`. The reference is the same, with `MQ` in place of `s_`. Pay it:

```sh
curl -X POST -H "Authorization: Bearer insecure-dev-mock-pay-token" -H "Content-Type: application/json" -d '{"reference":"MQ01MANHB9MBN7NGCRVHBZ2WPQZF"}' http://127.0.0.1:8000/mock/pay
```

6. The screen says "Paid". The speaker says the amount, once. Read the highest current of the supply meanwhile.
7. Press Repeat. It says the same again.
8. **Cancel.** Start a sale, press Cancel. The screen says "Cancelled". `sale list` shows it too.
9. **Late.** Pay the sale you just cancelled. Use the line above with
   `-d '{"reference":"MQ...","after_close":true}'`. The terminal says a late payment.
10. **Wrong amount.** Start a sale of 10 rupees. Pay it with `-d '{"reference":"MQ...","amount":500}'`, which is 5 rupees. The terminal
    warns. It must not say "Paid".
11. **Expired.** Start a sale and wait 5 minutes. The screen says "Not paid: expired".
12. **Server gone.** Stop `soundbox-server` with Ctrl and C, wait 20 seconds, start it again. The terminal says "Reconnecting..."
    and comes back by itself.

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| SAL-01 | Two phones read the QR | yes | yes | Reflections, or too little light |
| SAL-02 | Paid: right amount, once | yes | yes | Compare log, `sale list` and `payment list` |
| SAL-03 | Cancel on both sides | yes | yes | as above |
| SAL-04 | Expired after 5 minutes | yes | yes | as above |
| SAL-05 | Late payment announced | yes | yes | as above |
| SAL-06 | Server restarted | yes | yes | Log: "link down (reason ...)" |
| SAL-07 | Wrong amount: warning, not "Paid" | yes | yes | **Stop.** This is a money fault |
| SND-06 | Highest reading at TP1 (VBUS) in an announcement, in ampere | under 0.83 | at most 1.18 A | Over it: shorted speaker lead, or U5 |

A display on a bench supply is slow. It shows an average, not the peak. Test 3 in `stress-test.md` looks at the peaks.

## 10. Power cuts

Pull the plug, do not switch the charger. Wait 5 seconds before you plug in again, except where the step says less.

1. Start a sale. Unplug the terminal while the QR is there. Pay the sale with `curl`. Plug in. It must say the payment, once.
2. Unplug one second after it has finished speaking. Plug in. It must stay silent.
3. Start a sale, pay it, and unplug **while it speaks**. Plug in. Do this 10 times.
   It may say the same payment again after the start. That is allowed: the cut came before the number was stored. It must never lose one.
   Compare with `uv run soundboxctl payment list`.
4. Plug in and out 20 times, one second on and one second off. After the last time it must start normally.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| CUT-01 | Paid while off: said once | LS1 | yes | yes | Log: "message N stored" |
| CUT-02 | Not said again | LS1 | yes | yes | as above |
| CUT-03 | Payments lost in 10 cuts | LS1, PC | 0 | at most 0 payments | **Stop.** This is a money fault |
| CUT-04 | Good starts | J1 | 20 | at least 20 starts | Find out what the log says. Then do test 1 and 2 of `stress-test.md` |

## 11. Factory reset

1. Unplug. Hold Clear and Enter down. Plug in. Keep holding.
2. After about 2 seconds the screen says "Factory reset. Keep both keys held to erase the Wi-Fi and the settings".
3. Let go after 4 seconds. The terminal goes on as before and finds its Wi-Fi.
4. Do it again and hold for 10 seconds. The log says "restarting: factory reset". The Wi-Fi set-up opens.
5. Menu, 4 is not reachable during set-up. Join the Wi-Fi again and compare the device ID: it is the old one.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| FAC-02 | Let go early: nothing forgotten | SW4, SW16 | yes | yes | Firmware |
| FAC-01 | Held: Wi-Fi forgotten, ID kept | SW4, SW16 | yes | yes | Nothing happens: both keys must be down within 1.5 seconds of the start |

## 12. Update

Works only with way B of section 7, or with a file server that has a real certificate. Updates have been run in the emulator with its own
server. **The steps below have not been run.**

1. Build a version 0.1.1, in `firmware/`:

```sh
./build.sh dev -D PROJECT_VER=0.1.1 build
mkdir -p local/bench/www
cp build/dev/upi-soundbox.bin local/bench/www/good.bin
cp local/bench/www/good.bin local/bench/www/damaged.bin
printf 'X' | dd of=local/bench/www/damaged.bin bs=1 seek=500000 conv=notrunc
sha256sum local/bench/www/good.bin local/bench/www/damaged.bin
stat -c %s local/bench/www/good.bin
```

   The two checksums must differ. Write down the checksum and the size of `good.bin`.

2. Serve the folder. Two more terminals:

```sh
python3 -m http.server 8090 --bind 127.0.0.1 --directory local/bench/www
ncat --listen --keep-open --ssl --ssl-cert local/bench/server.pem --ssl-key local/bench/server.key --sh-exec "ncat 127.0.0.1 8090" 192.168.1.50 8444
```

3. Offer the **damaged** file with the checksum of the good one, in `backend/`:

```sh
uv run soundboxctl firmware offer --version 0.1.1 --url https://192.168.1.50:8444/damaged.bin --sha256 CHECKSUM --size SIZE
```

4. The idle screen says "Menu: update available". Press Menu, 5, Enter. The log must say "not installed" and the reason.
5. Offer `good.bin` the same way. Install it. The log says "installed", the terminal restarts, and after "READY" it says "this firmware has
   proved itself and is kept". Menu, 4 shows 0.1.1.
6. Now the way back. Build a version 0.1.2 as in step 1 and offer it. Press Menu, 5, Enter.
7. As soon as the log says "installed", stop the `ncat` on port 8443. Wait 5 minutes.
8. The log says "no connection since the update: going back". After the restart it runs 0.1.1. Start `ncat` again.
9. Take the offer away, and set the version back:

```sh
uv run soundboxctl firmware clear
```

```sh
./build.sh dev -D PROJECT_VER=0.1.0 build
```

| ID | What | Expect | Limits | If it is wrong |
|---|---|---|---|---|
| UPD-01 | Damaged file refused | yes | yes | **Stop.** This is a security fault |
| UPD-02 | Good file kept | yes | yes | The version in the file and the one in the offer must be the same |
| UPD-03 | Back after 5 minutes | yes | yes | Firmware |

## 13. Commands that do not exist

The tests above and in `stress-test.md` go around these gaps by hand. **None of this is in the firmware today.** They are proposals for
a bench option of the `dev` build that a release build cannot switch on.

| Proposal | Now you do instead | What it would make better |
|---|---|---|
| Accept a test authority from `local/`, in `dev` builds only | Change `certs/roots.pem` in a copy | No risk that the test authority reaches a real device |
| Play a steady tone, or noise, at the highest allowed level | Repeat key and volume tone | Tests 2, 3 and 4 with a known load |
| Hold the backlight at a chosen level | Bench CC resistor, and an open QR | Test 4 |
| Send Wi-Fi without a pause at full power | `ping` from the PC | Test 3 with the worst burst |
| Show key numbers, colour bars and a test pattern | Amount screen and QR | Sections 2 and 4 in one minute |
| Print both CC readings each second | Unplug and plug in | Section 6 |
| Print the reference of a new sale in the log | `sale list` | Section 9 |
