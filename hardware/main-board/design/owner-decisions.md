# Decisions for the owner

25 Dec 2026. Each one is **going ahead as recommended; owner may change it**. None is owner-approved. The whole design
record uses the recommended option. Figures are datasheet limits unless marked TYP; sources are in `parts.md` and
`review-resolution.md`. Prices are DigiKey India, one piece, 25 Dec 2026.

| # | Question | Recommended |
|---|---|---|
| 1 | How bad a charger must the terminal survive? | 20 V: TPS25974LRPWR |
| 2 | Which keypad switch? | Keep B3W-4150, check the first assembled board |
| 3 | How does the speaker survive an amplifier fault? | 8 W speaker, Visaton FRS 7 - 8 OHM |
| 4 | Soft-termination capacitors and anti-sulfur resistors? | Yes |
| 5 | Which 3.2 V regulator? | TPS629210DRLR |
| 6 | One supplier for the display? | Accept; buy "Rev1B only" |
| 7 | Test pads on straps GPIO3, 45, 46? | None: an exception to the test-point rule |
| 8 | Hold backlight and sound through a reset? | No, both go off |
| 9 | Is certification needed? | Researched: not for the prototype, very likely for a sale (UP-039) |
| 10 | Where does the speaker fire? | Away from the front: down, through slots in the case's base |
| 11 | Four layers, 90 x 178 mm? | Yes |
| 12 | Move the keypad 5 mm away from the display? | Not now; decide before the board is ordered |
| 13 | A PIN for the menu? | Open; no PIN today |

## 1. Input: 12 V or 20 V

| | A. TPS259530DSGR (clamps) | **B. TPS25974LRPWR (cuts off)** |
|---|---|---|
| Input absolute maximum | 20 V | **28 V** |
| Left on a 12 V adapter | About 1.36 W, 149 °C at idle: over its 125 °C rating | Off and cold |
| 20 V adapter | Over its rating at plug-in; the TVS is sacrificed | 26.9 V peak at 21 V on a 4 µH cable: survives on paper, to be tested |
| Highest 5 V rail | 5.9 V | 5.88 V |
| Current limit | 1.79–2.20 A | 1.50–1.98 A |
| Extra parts | TVS and damping | One more divider, four small capacitors, damping |
| Weak point | Runs hot with no warning | After a real over-voltage trip it may need a replug if the charger stays above 5.09 V |
| Stock, price | 10 636, ₹122.56 | 11 634, ₹162.79 |

- **Recommend B.** A wrong 9–12 V adapter is the likely mistake in a shop, and A overheats there.
- Both stay off after an overload until replugged. TPS25974ARPWR restarts by itself and fits the same pads: a
  fallback if B runs out (Mouser 43 860).
- **If you choose A:** U2, R3–R5, C12 change, R11, R12, C13, C14, C17 go, and SMAJ12A-E3/61 is added at J1.

## 2. Keypad switch

| | **A. B3W-4150** | B. Würth 430476073716 | C. MEC 5GTH935 |
|---|---|---|---|
| Life | 3 000 000 min | 500 000 | > 10 000 000 |
| Sealing | IP67 except the terminals | "Washable", no IP class | IP67 |
| Contact rating | 1–50 mA, 3–24 V | 50 mA, 12 V | 0.5–50 mA, 24 V |
| Temperature | −25 to 70 °C, 35–85 % humidity | −40 to 85 °C | −40 to 160 °C |
| Multilayer board | Maker asks for a check first | Wave, 250–260 °C, no board limit stated | IEC 60068-2-20; the surface-mount version takes reflow |
| Grounded frame | Yes | No | No |
| Force | 1.96 N | 1.6 N | 3.5 N |
| Stock; 16 pieces | 599; ₹1 811 | 848; ₹823 | 6 269; ₹5 015 |

- **Recommend A.** The grounded frame takes static from the customer's finger away from the electronics, and the chosen
  coloured key tops fit it. Its one open point is soldering heat, which the first assembled board settles.
- C is the better switch for monsoon humidity and life. Choose it if you want no soldering check. Its key tops were not
  selected.
- **If you choose B or C:** new footprint, new key tops, no switch ground, no first-board check.

## 3. Speaker

| | **A. Visaton FRS 7, 8 W, no resistor** | B. PUI AS06608PS-R + 2.2 Ω 2 W |
|---|---|---|
| Rating against the worst fault | 8 W against 6.0 W | 4 W against 3.3 W |
| Shorted speaker lead | Amplifier and eFuse limit it | Up to 8 W in the 2 W resistor. It opens only at 50 W |
| Loudness at 1 W, 1 m | 88 dB | 89 dB, less 2.1 dB in the resistor |
| Temperature | −40 to 100 °C | −20 to 50 °C |
| Coil data | 7.2 Ω, 0.6 mH (product page) | None published |
| Depth | 32 mm | 29 mm |
| Stock, price | DigiKey 938 (unverified), ₹1 668; Mouser 120, ₹1 700 | 2 029, ₹779.35, plus ₹34.62 for the resistor |

- **Recommend A.** B can leave a very hot resistor inside a plastic case. The screw holes match (75.5 mm diagonal).
- Not proven for either: steady DC in a coil that cannot move.
- If the FRS 7 cannot be bought: Visaton FRS 8 M - 8 OHM (30 W, 88 dB, 77 in stock, ₹2 014.34) also needs no resistor.
  It is larger and weighs 0.5 kg, so the case must grow.
- **If you choose B:** add FKN2WSJR-73-2R2 in series with OUTP, clear of all plastic.

## 4. Protective passives

| | **A. Murata GCJ + KOA RK73H-RT** | B. Standard GRM + standard resistors |
|---|---|---|
| Board bending | Passes a 5 mm flex test | Not compared |
| Sulfur in shop air | Resistors are anti-sulfur types | Not |
| Cost of the capacitors | ₹619 a board | ₹318 a board |

- **Recommend A.** A cracked capacitor fails short, and the largest ones sit on the supply rails. About ₹300 a board.
- **If you choose B:** same values, GRM parts named in `docs/research/passives-selection.md` section 10. Only C1's
  pads change (1210 to 1206).

## 5. Regulator: the rail must stay between 3.034 V and 3.300 V

| Option | Output, all tolerances | Verdict |
|---|---|---|
| **TPS629210DRLR**, 0.1 % resistors | 3.135–3.239 V | Fits: 101 mV and 61 mV. 11 303 in stock, ₹174.02 |
| TPS62902RPJR, same resistors | 3.141–3.243 V | Fits, but no stock until February 2027; harder package |
| TPS628501DRLR, same resistors | 3.138–3.247 V | Fits, but input limit 6 V is 0.12 V above the worst rail. 497 in stock |
| TPS62932, 30 k / 10 k | 3.117–3.284 V over temperature | 16 mV of margin |
| AP63203WU-7, fixed 3.3 V | 3.27–3.33 V | Fails |
| TPS62162DSGR (October draft) | 3.184–3.432 V | Fails |
| Linear regulator alone | – | 1.2 W of heat |
| Linear regulator after a buck | – | Two regulators; more parts for a margin already met |

- **Recommend TPS629210DRLR.** Widest margins with an 18 V input rating.
- **No maker guarantees load-step behaviour.** TI shows about ±45 mV in a picture (TYP). Firmware therefore writes eFuses
  only with the radio off.
- **If you choose another:** U3, R13, R14 and the layout around them change.

## 6. Display: one source

- Only Newhaven makes this panel. Mouser has 1 316, DigiKey 298 (unverified), 18 weeks. No drop-in second source was found.
- Panels before December 2024 (Rev1A) have no SPI. The order code is the same.
- **Recommend:** accept it, buy the panels for a build before ordering boards, and write "Rev1B only" on the order.
- **If you want a second source:** the board needs another connector and case window. NHD-2.4-240320AF-CSXP is the nearest
  relative; it is smaller and its stock was not checked.

## 7. No test pads on GPIO3, GPIO45, GPIO46

- Your rule asks for a pad on every boot strap. These three rely on weak internal pulls with no guaranteed strength, and
  a pad adds leakage and noise. GPIO45 wrong at start sets the wrong flash voltage.
- **Recommend:** no trace, no pad. GPIO0, the strap that is used, has one.
- **If you want pads:** they need pull resistors too (GPIO45 and GPIO46 to ground).

## 8. Reset behaviour

- Your "hold the last state" rule reads as a rule for lights, so it is not applied here.
- **Recommend:** backlight and amplifier go off in a reset, so a crashed program cannot leave noise or a frozen payment
  screen lit. The picture itself is kept.
- **If you want the backlight held:** it needs a latch chip.

## 9. Certification

- Researched on 25 December 2026: [`india-compliance.md`](../../../docs/research/india-compliance.md). Not legal advice.
- A prototype and a sandbox demo need nothing filed, as far as we found. A sale very likely needs BIS registration.
- **Recommend:** build the prototype now. Nothing in the rules changes a part of the circuit.
- What could change it: no Indian type approval (ETA) for the radio module. Look that up before buying more than a few.

## 10. Speaker: to the front or away from it

- **As drawn:** behind the display, firing down through slots in the base of a wedge-shaped case on feet (`case/`).
- **Why:** the board stays 90 mm wide, liquid cannot fall into the speaker, and neither a wall nor the counter closes it.
- **If you want it at the front:** board or case grows by about 70 mm. Placement, routing and case have to be done again.
- Nobody has heard it yet. By calculation it may sound a little boomy; a printed case will show it.

## 11. Four layers and the size

- Two layers cannot give the USB pair and the converter a closed ground. About a third of the board stays empty, so nothing is squeezed.
- **If you want it smaller:** the keypad (18 mm grid) and the display set the size, not the electronics.

## 12. Five millimetres more between display and keypad

- The case has only 2.9 mm there now, enough for a drip channel of 1.7 mm. A wider one would keep spilt tea away from the keys better.
- **The price:** the board grows to about 183 mm, the case comes close to the limit of a 220 mm printer, and part of the routing is done again.
- **Recommend:** print the case as it is, pour water over the keys, then decide. It has to be decided before the board is ordered.

## 13. A PIN for the menu

- Today anyone at the keypad can open the Wi-Fi set-up. Nothing in the menu can announce a payment.
- **With a PIN:** a customer cannot disturb the terminal, but a forgotten PIN would need a factory reset. The firmware is not written for it.
