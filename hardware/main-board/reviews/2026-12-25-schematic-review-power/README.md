# Main board schematic: independent review, power and protection

25 Dec 2026. Paper check only: nothing was built or measured.

- **Reviewed:** the KiCad netlist, schematic pages 2 and 3, the parts list and the power footprints.
- **Not reviewed here:** signals, display, audio signals, keypad and mechanics.
- **Limits** are guaranteed minimum or maximum values. **TYP** marks anything that is not guaranteed.
- **Pages** are PDF pages of files in `../../datasheets/`. "TPS2597" is `ti-TPS2597-SLVSGG5D.pdf`, "TPS629210" is
  `ti-TPS629210-SLVSGE0B.pdf`, "TLV809E" is `ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf`.
- My own check came first. The design record's reasoning was compared afterwards (section 3.8).

## 1. Verdict

**Yes, after the fixes.** This half may go to layout once SP-M1 and SP-M2 are in the schematic.

- No blocker. No power pin is wired wrongly, and no power footprint is wrong.
- Two majors. One adds a capacitor that is already in the parts list; the other changes a capacitor value.
- SP-m1 is a resistor value change. Make it in the same edit.

The four points the author could not settle:

| # | Question | Answer |
|---|---|---|
| 1 | PG and PGTH of U2 at ground | **Settled: safe.** Section 3.2 |
| 2 | Land patterns for KOA and Susumu resistors | **KOA settled:** KOA publishes one, and the present pads work (SP-m5). **Susumu:** none found; the same pads suit its body size |
| 3 | Can 5V0 pass the amplifier's 6 V limit? | **Yes, in one case:** the charger runs away upwards while the terminal is on. Not at plug-in. A smaller C13 makes it about four times harder (SP-M2) |
| 4 | 28 V rating against a live 20 V plug-in | **Paper cannot prove it.** It holds in the model for cables up to about 3 µH. SP-m1 adds about 1 V of margin. Test it (section 4) |

## 2. Findings

- **Blocker:** the board would not work or would be unsafe.
- **Major:** a maker's absolute limit can be passed in a case the design says it handles. Fix before layout.
- **Minor:** thin margin, missing rule or wrong statement. **Note:** for information.

### Major

| ID | What is wrong | Evidence | Change |
|---|---|---|---|
| **SP-M1** | **U2's EN pin passes its absolute maximum when a live 20 V charger is plugged in.** The record checks only the steady 21 V value | TPS2597 p.5: EN/UVLO 6.5 V absolute. Net EFUSE_EN: U2.1, R4 499k, R5 200k, TP18, no capacitor. The pin follows the ringing. It reaches 6.5 V when VBUS reaches 22.7 V, or 21.6 V with resistors at end of life. My peaks: 6.5 / 7.1 / 7.5 V at 1 / 2 / 3 µH of cable; 7.9 V at 3 µH and end of life. It lasts 5–9 µs | Add **C17, 10 nF, GCJ188R71H103KA01D** (same part as C14) from EFUSE_EN to GND at U2 pin 1. The pin then stays at its steady value, 6.0 V, or 6.32 V at end of life. Start is about 2–3 ms later |
| **SP-M2** | **C13 delays the over-voltage cut-off so much that 5V0 can pass 6 V.** The record accepts this as a residual risk. It can be cut at no cost | MAX98357A p.4: 6 V absolute. Net EFUSE_OVLO: 9.08 kΩ × 10 nF = 91 µs, 100 µs at +10 %. Trip is at 5.88 V at most, so a source rising faster than 1.2 V/ms passes 6.0 V. At 3 V/ms 5V0 reaches 6.16 V, at 6 V/ms 6.39 V, at 30 V/ms 7.45 V | **C13 = 2.2 nF, 50 V, X7R, 0603, same Murata GCJ188 series.** The allowed rise becomes 5.3 V/ms. Plug-in still does not trip it (section 3.3). 4.7 nF is the cautious choice: 2.5 V/ms. Exact part number, stock and datasheet still to be checked |

### Minor

| ID | What is wrong | Evidence | Change |
|---|---|---|---|
| SP-m1 | **The 26.1 V plug-in peak is for cables up to 2 µH only.** The claim "survives 20 V" does not say so | TPS2597 p.5: IN 28 V absolute. My model at 21 V with 30 mΩ of cable: 27.2 V at 3 µH, 28.1 V at 4 µH. If C1 falls to 2.0 µF: 28.2 V at 3 µH. C1's loss under voltage is TYP data | **R101 = R102 = 2.7 Ω** (same KOA SG73P 1206 series, SG73P2BTTD2R7J by its ordering code; stock not checked). Peaks fall to 26.1 V at 3 µH and 27.0 V at 4 µH. Do not use 3.3 Ω or more: it reaches the −10 V/µs input limit (p.5) already at about 0.3 µH. State the cable limit in the record |
| SP-m2 | **No layout rule puts a capacitor at U2 OUT** | TI wants at least 1 µF physically close to OUT (TPS2597 p.40, p.42). C2 is placed at U3, C5 at U5 | Rule: place U3 and C2 directly beside U2 OUT, so C2 serves both. If that is impossible, add 1 µF at U2 OUT |
| SP-m3 | **The 3V3 and 5V0 test pads invite someone to feed the board.** The fixture row has 3V3 next to the UART, like a programming adapter | Feeding 3V3 lifts U3's SW above VIN + 0.3 V through L1 (absolute maximum, TPS629210 p.4). Feeding 5V0 lifts U2's OUT above IN + 0.3 V (TPS2597 p.5) and makes the USB plug live | Record it: "measure only, never feed; power only through J1 or the VBUS pad". Label the pad "3V3 OUT". The adapter's supply wire stays open |
| SP-m4 | **"A short latches off until replug" is only true on a strong source** | On a weak source a short on 5V0 pulls VBUS below the 3.5–4.2 V turn-off, and the terminal retries again and again. Clearing a latch needs EN under 0.45 V, so VBUS under about 1.6 V. That takes 0.3 s after unplugging, about 1 s with charge left on 5V0, and longer if only the wall switch is used | Correct architecture 2.2 and UP-027. User instruction: "unplug the cable for 5 seconds" |
| SP-m5 | **"The library has no land pattern for KOA" can be closed** | KOA Appendix B, "Pad Dimensions", https://www.koaspeer.com/pdfs/Appendix_B.pdf, reflow. 0603: gap 1.0, overall 2.0, width 0.6 mm. 1206: 2.2, 4.0, 1.4 mm. Footprints here: 0603 0.85, 2.45, 0.95; 1206 1.8, 4.05, 1.75 | Keep the pads: they cover KOA's area and leave a larger fillet. Add the document to the library |

### Notes

| ID | Note |
|---|---|
| SP-n1 | **C12 sits exactly at TI's limit.** Above 10 nF on dVdt TI wants 100 Ω in series (TPS2597 p.25). 10 nF +10 % is above it. Optional: use C13's 2.2 nF here too. The ramp becomes 0.56–3.3 V/ms and the inrush at most about 80 mA |
| SP-n2 | **No TVS on VBUS: I agree, for plug-in and static.** A TVS2200 clamps at up to 28.35 V at 35 A (TI datasheet), so it does not guarantee 28 V either. Mains surge through a poor charger stays uncovered, as the record says |
| SP-n3 | **The −10 V/µs input limit can be passed** by a dead short on VBUS or 5V0, and by a source near 20 V on a cable shorter than about 0.2–0.3 µH. 5 V chargers stay well inside |
| SP-n4 | **After an over-voltage trip** U2 releases only below 5.09–5.36 V. A charger resting above 5.09 V may need a replug |
| SP-n5 | **A poor cable can cause a restart loop:** on by 4.57 V, off between 3.52 V and 4.17 V. The supervisor makes each restart clean |
| SP-n6 | **The supervisor may trip as low as 2.871 V;** the module wants 3.0 V. The next higher threshold would not fit under the 3.135 V rail. Nothing to change |
| SP-n7 | **Between 5.5 V and 5.88 V** the amplifier is outside its operating range but inside its absolute limit. Acceptable as a fault |

No part in this half should be removed. Each has a job, and SP-M1 is the only addition.

## 3. Checked and found right

### 3.1 USB-C input

| Item | My number | Limit |
|---|---|---|
| Rd on each CC pin | 5.1 kΩ, 4.97 kΩ with the divider | 5.1 kΩ ±10 % |
| CC level at the GPIO: 500 mA source | 0.16–0.24 V | decision at 0.328 V |
| Same, 1.5 A source | 0.41–0.48 V | above 0.328 V |
| Same, 3 A source | 0.755–0.886 V | below Espressif's 1.4 V start-up rule |
| C1 + C11 on VBUS | 3.5–5.4 µF | 1–10 µF for a Type-C sink |
| Both plug orientations | A and B rows of VBUS, GND, D+ and D− joined | – |
| U6 | Channels on CC1, CC2, D+, D−. Pins 6, 7, 9, 10 have no internal connection (p.4) | – |

### 3.2 U2 eFuse

| Item | My number | Limit |
|---|---|---|
| Turns on | at 4.57 V or below | 4.75 V charger minimum |
| Over-voltage trip | 5.592–5.878 V | above 5.5 V, below 6 V |
| Current limit, new / end of life | 1.55–1.905 A / 1.50–1.98 A | 1.24 A peak load at 5.0 V, 1.19 A at 4.5 V |
| Overload time allowed by C14 | 3.6–12.8 ms | – |
| Turn-on ramp with C12 | 0.12–0.72 V/ms | – |
| Steady 21 V: IN / EN / OVLO / C1 / C11 | 21 / 6.32 / 4.44 / 21 / 21 V | 28 / 6.5 / 6.5 / 50 / 100 V |

- **PG and PGTH at ground are safe.** PG is an open-drain output (block diagram p.21), so ground cannot short a driver.
  PGTH only feeds the PG logic. Neither can stop the power switch. Both pins allow −0.3 to 6.5 V (p.5). TI does not
  describe this wiring for unused pins, and its own tests leave both open (p.7).
- **Wrong charger, 9, 12, 15 or 20 V, steady:** U2 stays off and cold. Nothing passes to 5V0.
- **Wrong charger at plug-in:** at 21 V the lockout pin trips after about 30 µs. EN needs about 0.3 ms with
  C17. So the output never starts. At 9 V the order is the same: about 0.1 ms against 0.9 ms.

### 3.3 C13 at 2.2 nF: does a good charger still start?

Trip level is 1.183 V at the lowest. The figures use the highest divider ratio and C13 25 % low.

| Event | 5.25 V source | 5.5 V source |
|---|---|---|
| Plug-in, 0.3–4 µH | 1.110 V | 1.163 V |
| 15 kV static into VBUS, ideal parts | 1.113 V | 1.166 V |
| 1 A load switched off at once, 2.2 nF | 1.136 V | **1.189 V** |
| Same, 4.7 nF | 1.115 V | 1.168 V |

- The one figure above the trip level needs a charger at exactly 5.5 V under load and an instant 1 A step.
- The capacitor itself is needed. Without it the pin reaches 1.43 V on a 5.25 V charger.

### 3.4 U3 buck, 3V3

| Item | My number | Limit |
|---|---|---|
| 3V3, all tolerances | 3.135–3.239 V, nominal 3.192 V | below 3.300 V for eFuse writes (ESP32-S3 p.64) and panel logic (Newhaven p.7) |
| Load | 0.52 A | 1 A |
| Coil ripple | 0.26 A at 5.0 V, 0.33 A at 5.88 V | peak 0.69 A against 3.3 A saturation |
| MODE at 5V0 | external feedback, 2.5 MHz, forced PWM, discharge (Table 8-1) | as intended |
| Heat, at an assumed 85 % efficiency | 0.30 W × 120 °C/W (p.5) = 36 °C rise | 86 °C in the chip at 50 °C ambient, against 125 °C |

- **Short on 3V3:** the buck limits its own current and then shuts down on heat.
- **Buck starts while 5V0 still ramps:** about 1 W in U2 for up to 40 ms. TI's curve shows more than 10 s to shutdown
  at 1.69 W (TYP). Module, sound and backlight are off then.

### 3.5 U4 reset

- Trip 2.871–2.989 V, release up to 3.033 V. The rail is at least 3.135 V, so 101 mV remain.
- Pin order is 1 GND, 2 RESET, 3 VDD (TLV809E p.4–5). The netlist matches.
- R39 lets a fixture pull CHIP_PU low without fighting the output.

### 3.6 Order of events and back-feeding

| Case | Result |
|---|---|
| Normal start | U2 ramps, U3 starts, U4 releases reset after 130–270 ms |
| Slow ramp or brownout | U2 switches once at its threshold. U4 holds reset below its trip level |
| USB data lines on an unpowered board | Through the ESP32's pins only, behind 22 Ω. No path to VBUS except through 3V3 (SP-m3) |
| Unplug | 5V0 falls faster than VBUS, because the loads are on 5V0. No large reverse current through U2 |

### 3.7 Footprints

I measured the pads and compared them with the makers' drawings: number, position, size and orientation.

| Part | Drawing | Result |
|---|---|---|
| U2 RPW0010A | TPS2597 p.52–53 | matches; no separate exposed pad |
| U3 DRL0008A | TPS629210 p.49 | matches |
| U4 DBZ0003A | TLV809E p.43 | matches |
| U5 T1633+4 | ADI 90-0031 rev C | matches; exposed pad 1.23 mm to GND, supply pins 7 and 8 |
| U6 DQA0010A | `ti-TPDxE05U06-SLVSBO7O.pdf` p.29 | matches |
| Q1 | AOS PO-00001 rev N; pin picture, AO3400A p.1 | matches; 1 gate, 2 source, 3 drain |
| L1 | Murata p.5 | matches |
| C1–C14 | Murata land tables, reflow | match |
| D1 | Kingbright p.1 | matches; pin 1 is the cathode, at GND |
| J1 | GCT drawing p.1 | matches |
| R 0603, 1206 | KOA Appendix B | larger than KOA's, usable (SP-m5) |

### 3.8 Where I disagree with the record

| Record | My result |
|---|---|
| Architecture 9: EN "6.32 V, ok" | True when steady, not at a live plug-in (SP-M1) |
| Architecture 2.2: C13's cost accepted | Not necessary; a smaller value keeps the benefit (SP-M2) |
| UP-027: "hold a live 21 V plug-in to 26.1 V" | Only up to 2 µH (SP-m1) |
| UP-027 and architecture 2.2: shorts latch | Not on a weak source (SP-m4) |
| Self-review, open point 2: no KOA land pattern | KOA has one (SP-m5) |

I agree with the self-review's pin results for U2–U6, D1 and Q1, and with the older power review on the rail, the CC
network and the supervisor. Its fix list for the old eFuse no longer applies.

### 3.9 How the numbers were made

- **Plug-in model:** ideal voltage step, cable L and R in series, C11 at the pin, R101 ‖ R102 in series with C1, both
  dividers with their pin capacitance. Solved step by step in Python at 1–2 ns.
- **Values at 21 V:** cable 30 mΩ, C11 0.1 µF, C1 2.6 µF, EN pin 10 pF. End of life for R4 and R5: ±3.6 %.
- **Lockout delay:** source slope × 9.08 kΩ × C13, plus 1.2 µs response (TYP), on top of 5.878 V.
- **Check by hand:** (6.0 − 5.878) V ÷ (9.08 kΩ × 11 nF + 1.2 µs) = 1.2 V/ms.

## 4. What paper cannot settle

Test on the first board, in this order. The two tests that can destroy it come last.

| # | Open point | Test | Pass |
|---|---|---|---|
| 1 | Nuisance trips | Good chargers at 5.25 V and 5.5 V. 50 plug-ins each, and sound at full volume | Always starts, never drops out |
| 2 | Buck droop in a Wi-Fi burst. TI shows pictures only | Probe 3V3 while transmitting with sound and backlight on | 3.04–3.30 V |
| 3 | Heat | One hour at full load in the closed case, warmest room expected | U2 and U3 under 105 °C |
| 4 | Shorts on 5V0 and 3V3. TI's response time is TYP | Short each rail with a strong and a weak charger. Then unplug for 5 s | Recovers; nothing hot |
| 5 | Source runaway | Terminal on. Ramp the supply from 5 V to 9 V at 1, 3 and 5 V/ms. Probe 5V0 | 5V0 under 6.0 V |
| 6 | Live 20 V plug-in: contact bounce, real cable, C1's real loss | Plug a live source in 20 times each with 0.3, 1, 2 and 3 m cables: first at 9 V, then 12 V, then 21 V. Probe VBUS at C11 with a short ground spring, and EFUSE_EN | VBUS under 28 V, EN under 6.5 V, 5V0 stays at 0 V |
| 7 | Static into VBUS and the shell. U2 is rated only ±2 kV (HBM, p.5) | IEC 61000-4-2 test | No damage; a restart is acceptable |

**Not checked**

- Stock, price and datasheets of the two changed values (2.2 nF, 2.7 Ω).
- C1's capacitance under voltage: typical data only, and not in the datasheet library.
- TI's forum answers on PG and PGTH: the pages refused access. The result above rests on the datasheet.
- A Susumu land pattern: none found.
- The amplifier-fault total of 1.58 A: taken from the record, not calculated again.
