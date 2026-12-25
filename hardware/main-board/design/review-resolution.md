# Review resolution

25 Dec 2026. One row per finding from both paper reviews, the passives note and the datasheet library notes.

- **D-** = digital review, **P-** = power review, **S-** = passives note (section 7 items 1–11, section 8 items 8.1–8.4),
  **L-** = datasheet library mismatch.
- **adopted** = as the review proposed. **changed** = the problem is accepted, the fix differs. **rejected** = no change.
  **owner (OD n)** = going ahead as recommended in `owner-decisions.md`; owner may change it.
- "Budget n" = section n of `budget/budget-output.txt`. "Arch n" = section n of `architecture.md`.

## 1. Where the two reviews disagreed

| Question | Digital | Power | Settled at | Why |
|---|---|---|---|---|
| Highest 5 V rail | 5.7 V | 5.9 V | **5.88 V** | 5.9 V was right for the old eFuse: the output follows the input to VOVC, not VCLAMP. The new eFuse cuts off at 5.592–5.878 V (budget 1) |
| Backlight ballast | 130 Ω | 137 Ω | **130 Ω** | 137 Ω protected a 100 mA limit that Newhaven does not state. The panel's operating and life-test point is 160 mA TYP. Worst case is 124 mA (budget 5) |
| Speaker fix | 2.2 Ω 2 W chip | 2.2 Ω fusible | **8 W speaker, no resistor** | A shorted lead leaves up to 8 W in a 2 W part. The fusible type checked opens only at 50 W (budget 6) |

## 2. Digital review

| ID | Finding | Result | What was done |
|---|---|---|---|
| D-B1 | CC wired to ADC pins breaks the start-up rule | adopted | 100 kΩ / 100 kΩ + 0.1 µF per pin. Pin ≤ 1.036 V (budget 7) |
| D-B2 | Speaker does not survive the amplifier fault | owner (OD 3) | FRS 7 - 8 OHM, 8 W, instead of a resistor. 6.0 W worst case |
| D-M1 | Rail can reach 3.43 V, two parts stop at 3.30 V | owner (OD 5) | TPS629210DRLR, 3.135–3.239 V (budget 3) |
| D-M2 | Panel connector undefined, pin order reversed | adopted | Arch 4, all 40 pins, circuit = 41 − pin |
| D-M3 | Rev1A panel shorts 3.3 V | changed | "Rev1B only" (OD 6). Shared strap resistor is 1.02 kΩ, not 470 Ω: already on the BOM, level still 0.83 × VDDI |
| D-M4 | GPIO0 has no external pull-up | changed | 5.1 kΩ instead of 10 kΩ: already on the BOM |
| D-M5 | ESD arrays alone do not protect the GPIOs | changed | 22 Ω on USB. Eight single 49.9 Ω on the keypad: 47 Ω is not stocked in this series, and one broken array would take out four lines |
| D-M6 | B3W on a multilayer board needs conditions | owner (OD 2) | All seven conditions in arch 6 and 7 |
| D-m1 | Backlight has eight LEDs, not four | adopted | Text corrected; 130 Ω per cathode stands |
| D-m2 | Backlight figures were from Rev 10 | adopted | Rev 11 figures used |
| D-m3 | Gate driven with no series resistor | changed | 1.02 kΩ instead of 470 Ω: on the BOM. Edge about 1.6 µs, 3 % of a 20 kHz period |
| D-m4 | CSX and /RES float in reset | changed | 5.1 kΩ instead of 10 kΩ: on the BOM |
| D-m5 | SDO and TE not connected | adopted | GPIO41, GPIO42 |
| D-m6 | No series resistor on the SPI clock | changed | 22 Ω instead of 33 Ω: same part as USB |
| D-m7 | FPC slightly outside Molex's tolerances | adopted | Accepted: Newhaven names this connector for this panel |
| D-m8 | Actuator rated for 20 cycles | adopted | Arch 7 |
| D-m9 | Tail carries parts and a shield | adopted | Layout rule 12 |
| D-m10 | Speaker inductance unknown | adopted | FRS 7: 0.6 mH (Visaton product page) |
| D-m11 | Amplifier above 5.5 V in an adapter fault | adopted | Lockout at ≤ 5.878 V, 6 V absolute (budget 1) |
| D-m12 | Speaker size wrong in the report | changed | Now FRS 7: 66.5 mm, 32 mm deep |
| D-m13 | Two keys can short two row drivers | adopted | F8. 33.7 mA at worst if firmware gets it wrong (budget 8) |
| D-m14 | Phantom keys without diodes | adopted | F8 |
| D-m15 | Nothing can pull CHIP_PU low | changed | 1.02 kΩ instead of 1 kΩ: on the BOM |
| D-m16 | GPIO0 must be reachable to flash a blank module | adopted | BOOT pad in the fixture row |
| D-m17 | Add a Tag-Connect footprint | changed | The six signals are plain pads in one 2.54 mm row. Pads are required anyway; a second access type adds nothing |
| D-m18 | One reflow, 235–250 °C, MSL 3 | adopted | Arch 7 |
| D-m19 | Two outlines of the USON-10 | adopted | Layout rule 10 |
| D-m20 | No fiducials or panel rules | adopted | Layout rule 16. The assembler's own limits are still **UNVERIFIED** |
| D-n1 | USB-OTG download mode drives three pins | adopted | F5 |
| D-n2 | Leave straps 3, 45, 46 without copper | owner (OD 7) | No trace, no pad; an exception to the test-point rule |
| D-n3 | USB flashing stops in light sleep | adopted | F12 |
| D-n4 | Amplifier clock rules | adopted | F6 |
| D-n5 | Backlight life | adopted | F10 |
| D-n6 | PWM bands on phone cameras | adopted | F10 |
| D-n7 | Factory reset needs no part | adopted | F13 |
| D-n8 | Join D+ and D− on both rows | adopted | Arch 2.1 |
| D-n9 | Speaker limits the product to 50 °C | adopted | FRS 7 is −40 to 100 °C. The limit is now 70 °C: panel and switches |
| D-n10 | "Hold the last state" not applied to backlight and amplifier | owner (OD 8) | Both go off in reset |
| D-n11 | Certification not checked | owner (OD 9) | Still **UNVERIFIED** |

## 3. Power review

| ID | Finding | Result | What was done |
|---|---|---|---|
| P-B1 | CC sensing wired to the GPIOs | adopted | Same as D-B1. One threshold, 328 mV |
| P-M1 | Rail can exceed 3.30 V | owner (OD 5) | Same as D-M1. Range recomputed with resistor drift: 3.135–3.239 V, wider than the review's 3.152–3.225 V |
| P-M2 | 9–18 V survival and hot-plug not proven | owner (OD 1) | 28 V eFuse with cut-off. Two 2.2 Ω in parallel: a single 1 Ω at 0805 or 1206 exceeds its pulse chart at 20 V; a single 2.2 Ω breaks TI's −10 V/µs input limit. No TVS needed |
| P-M3 | Speaker fault, 1.5 A claim | owner (OD 3) | As D-B2. The fault total is 1.58 A; "below 1.5 A in every case" is withdrawn |
| P-M4 | 500 mA operation cannot be guaranteed | adopted | Recorded as best effort. F1, F2 |
| P-m1 | Ceiling is 5.9 V, not 5.7 V | adopted | Section 1 |
| P-m2 | 137 Ω instead of 130 Ω | rejected | Section 1 |
| P-m3 | dVdt pin open | changed | 10 nF for the new part: 15 mA, 8–40 ms |
| P-m4 | EN above its limit at high input | changed | 499 kΩ / 200 kΩ: 6.32 V at a 21 V fault, limit 6.5 V |
| P-m5 | FLT unused | rejected | The chosen part has no FLT. When it trips the MCU has no power, so it could not read the pin |
| P-m6 | VOS not mentioned | adopted | Arch 2.3 |
| P-m7 | Buck current limit not guaranteed | adopted | Gone with the TPS62162. New part: 1.5–2.1 A over temperature |
| P-m8 | Dropout figure is an estimate | adopted | Turn-off is now 3.52 V at the lowest, 0.52 V above the buck's start-up level |
| P-m9 | Push-pull supervisor | changed | Kept; R39 makes an external reset possible |
| P-m10 | Fast power loss | adopted | F11 |
| P-m11 | Diagram shows 22 Ω to LED-A | adopted | New diagram, arch 1 |
| P-m12 | No copper under the coil | adopted | Layout rule 6 |
| P-m13 | Test-point list too short | changed | 40 pads. No EFUSE_ILM pad (TI: under 50 pF). No BUCK_PG pad: 3V3 and CHIP_PU show the same |
| P-m14 | 13 eFuses in stock | adopted | New part: 11 634 |
| P-m15 | 2.0 A limit above a 1.5 A source | changed | 1.50–1.98 A over life. A short can still exceed 1.5 A for up to 12.8 ms |
| P-m16 | "PSD" wording | adopted | Not used in this record |

The power review's verdicts A1–A6, C1–C4 and D1–D3 answer the S and L rows below and add no findings.

## 4. Passives note

| ID | Item | Result | What was done |
|---|---|---|---|
| S-1 | C3, C4 derate too far | adopted | 22 µF 25 V X7S 1210 |
| S-2 | C5 derates too far | adopted | 10 µF 16 V 1206 |
| S-3 | C1 at a 20 V fault | adopted | 4.7 µF 50 V 1210 |
| S-4 | C2 | adopted | Same part as C5 |
| S-5 | R4 200 kΩ too low | changed | Replaced with the new divider (P-m4) |
| S-6 | Column pull-ups, true minimum current | changed | Singles adopted. Value now 2.2 kΩ: on the lower rail 2.7 kΩ gives 0.99 mA |
| S-7 | Current-limit tolerance | adopted | Resistor tolerance is included (budget 4) |
| S-8 | Backlight figure used nominal resistors | adopted | Budget 5 uses the low end |
| S-9 | LED resistor | adopted | 1.02 kΩ |
| S-10 | SD_MODE resistor 5.1 kΩ | adopted | 2.17 V, 1.5 V needed |
| S-11 | 0402 to 0603 | adopted | |
| S-8.1 | CC sense and the start-up rule | changed | Split Rd rejected: a clamped pin could hide the sink. See P-B1 |
| S-8.2 | Inrush is typical only | adopted | C12 |
| S-8.3 | C1 too far from the eFuse | adopted | C11 at the pin |
| S-8.4 | Large capacitors and bending | adopted | Layout rule 14 |

## 5. Datasheet library mismatches

| ID | Mismatch | Result | What was done |
|---|---|---|---|
| L-1 | Panel LED current: 160 mA TYP, no maximum; −20 to 70 °C absolute | adopted | Budget 5; arch 10 |
| L-2 | FPC tolerances, 0.5 A and 50 V, 20 cycles | adopted | As D-m7, D-m8. 0.124 A |
| L-3 | Amplifier supply, LRCLK rule, coil, exposed pad, no pads on the outputs | adopted | Arch 2.6, F6. Probe at J3 |
| L-4 | Speaker size | changed | As D-m12 |
| L-5 | TPS62162 limit only at 12 V, 25 °C; 3.3 µH advice | adopted | Part replaced; 2.2 µH is in the new part's table |
| L-6 | eFuse 5 µs response is typical | adopted | Also typical in the new part. Arch 9 |
| L-7 | ILM and dVdt traces short, no pad on ILM | adopted | No pad |
| L-8 | TPD4E05U06 has two outlines | adopted | As D-m19 |
| L-9 | AO3400A 48 mΩ at 25 °C only | adopted | Loss under 1 mW at 0.124 A |
| L-10 | Murata coil: no copper beneath; "recommended: NO" | adopted | Rule 6. The flag is still **UNVERIFIED** |
| L-11 | JST wire range, "(LF)(SN)" label | adopted | AWG 28–22 |
| L-12 | B3W hole pattern and precautions | adopted | Rule 15, arch 7 |
| L-13 | USB4105 CC pins 1.25 A | adopted | Under 1 mA here |
| L-14 | HDG 499 Ω on U0TXD | rejected | The net is a pad beside the module; no trace to radiate |
| L-15 | HDG: USB series resistors, no large capacitor on GPIO0, antenna 15 mm, pads away from it | adopted | R19, R20; rule 8 |
| L-16 | Module pad may be left open; 250 °C reflow limit | changed | Pad is soldered for heat and ground; limit in arch 7 |

## 6. Found while writing this record

| ID | Finding | What was done |
|---|---|---|
| N-1 | The cut-off eFuse releases only below 5.09–5.36 V. Plug-in ringing could lock out a good 5.25 V charger | C13 (budget 2) |
| N-2 | 2.7 kΩ pull-ups fall to 0.99 mA on the lower rail; the switch needs 1 mA | 2.2 kΩ (budget 8) |
| N-3 | A fusible 2.2 Ω resistor does not open at the power available here | 8 W speaker (OD 3) |
| N-4 | The damping resistor's own pulse rating and TI's −10 V/µs limit were not checked | Two 2.2 Ω 1206 in parallel (budget 2) |

## 7. Count

| Result | Findings |
|---|---|
| adopted | 60 |
| changed | 19 |
| rejected | 3 |
| owner decision, going ahead as recommended | 9 |
| **Total** | **91** |

Plus the four new findings in section 6.

## 8. Independent schematic reviews, 25 December 2026

Reports: [signals half](../reviews/2026-12-25-schematic-review-signals/README.md),
[power half](../reviews/2026-12-25-schematic-review-power/README.md). No blocker. Three majors, all fixed the same day.
Every major was checked again in the datasheets and with a separate calculation before the change.

| ID | Finding | Result | What was done |
|---|---|---|---|
| SD-M1 | The amplifier is switched on while the module resets: GPIO39 has a pull-up | adopted | AMP_SD moved to GPIO47 (module pin 24). New gate "off in reset", with a planted fault |
| SP-M1 | U2's EN pin passes 6.5 V when a live 20 V charger is plugged in | adopted | C17 10 nF at EN. Own calculation: 8.1 V without it, 6.32 V with it (budget 2) |
| SP-M2 | C13 delays the over-voltage cut-off too long | changed | **4.7 nF, not the 2.2 nF proposed.** The review left out the capacitors on 5V0. With them 2.2 nF gives 1.214 V at the pin when a load stops on a 5.5 V charger, over the 1.183 V trip |
| SP-m1 | 26.1 V holds for cables up to 2 µH only | adopted | R101, R102 2.7 Ω. The record gives the peak per cable and says that paper does not prove it |
| SP-m2 | No capacitor at U2 OUT | adopted | Layout rule 1: U3 and C2 beside U2 OUT |
| SP-m3 | Test pads 3V3 and 5V0 invite feeding the board | adopted | Arch 5: measure only; label "3V3 OUT" |
| SP-m4 | A short does not always latch off | adopted | Arch 2.2; "unplug the cable for 5 seconds" |
| SP-m5, SD-n3 | KOA does publish land patterns | adopted | In the library: `koa-land-patterns-appendix-B.pdf`. Pads stay |
| SD-m1 | Chip select to clock is 12.5 ns, the panel wants 15 ns | adopted | One clock before and after, in `sb_panel.c` |
| SD-m2 | Solder mask open over the whole ground pad and its vias | adopted | Nine mask windows of 0.9 mm, vias covered, holes 0.3 mm |
| SP-n1 | C12 sits exactly at TI's limit | adopted | 4.7 nF, the same part as C13 |
| SD-n1 | R35, R36 do not do what the record says | changed | R36 removed. R35 stays, with its real reason |
| SD-n2 | Rule F8 and the firmware differ | adopted | F8 now says what the tested code does |
| SD-n4 | J3 holes | adopted | 1.0 mm is the finished size after plating; goes into the fabrication notes |
| SD-n5, n6 | Display bend, antenna area | adopted | Input for the placement |
| SD-n7, n8, SP-n2 to n7 | Notes | no change | The reviewers ask for none |

Section 11 of `architecture.md` collects the tests that paper cannot replace.
