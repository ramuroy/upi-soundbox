# Passives and indicator LED: part selection for the main board

Written 25 Dec 2026. Closes BOM lines 13b and 15–28 of `hardware-components.md` section 8 (RN1, D1, R1–R9, C1–C10),
which the draft left generic.

How to read this file:

- Every rating is cited to a datasheet, its revision and a PDF page. IC datasheets are the copies in
  `hardware/main-board/datasheets/` (listed in that folder's `manifest.md`). Passive and LED datasheets are the copies
  listed in `hardware/main-board/datasheets/manifest-passives.md`.
- **typ** marks a typical value. Typical values are shown for information and are never used as a guarantee.
- **UNVERIFIED** marks anything that could not be confirmed. Section 9 collects them.
- Board assembly: the coordinator relayed an owner rule of 14 Dec 2026 that boards are fab-assembled by default, so any
  package is allowed. Packages below were chosen on reliability first, then on fewest distinct parts.
- Nothing here changes a recorded decision by itself. Where a value differs from UP-014, UP-016 or UP-017, section 7
  says so and the lead needs to record it.

## 1. Final table

| Ref | Value | Exact MPN | Maker | Package | Key ratings (guaranteed) | Why this part |
|---|---|---|---|---|---|---|
| C1 | 4.7 µF ±10 % 50 V X7R | **GCJ32ER71H475KA12L** | Murata | 1210 (3.2 × 2.5 × 2.5 mm) | 50 V; −55 to 125 °C; soft termination, board-flex test 5 mm; AEC-Q200 | VBUS before the eFuse. 2.5 × margin at a 20 V faulty adapter; soft termination because it sits next to the USB-C connector on unprotected VBUS |
| C2, C5 | 10 µF ±10 % 16 V X7R | **GCJ31CR71C106KA15K** (same part on a 180 mm reel: …KA15L) | Murata | 1206 (3.2 × 1.6 × 1.6 mm) | 16 V; −55 to 125 °C; soft termination, 5 mm flex; AEC-Q200 | 5 V rail: buck input (C2) and amplifier bulk (C5). One part for both |
| C3, C4 | 22 µF ±10 % 25 V **X7S** | **GCJ32EC71E226KE02L** | Murata | 1210 (3.2 × 2.5 × 2.5 mm) | 25 V; −55 to 125 °C (±22 %); soft termination, 5 mm flex; AEC-Q200 | 3.3 V rail: buck output (C3) and module (C4). Loses under 1 % at 3.3 V (**typ**) |
| C6–C10 | 0.1 µF ±10 % 100 V X7R | **GCJ188R72A104KA01D** | Murata | 0603 (1.6 × 0.8 × 0.8 mm) | 100 V; −55 to 125 °C; soft termination, 5 mm flex; AEC-Q200 | All 0.1 µF decoupling. Usable on every rail, VBUS included |
| R1, R2, R8 | 5.1 kΩ ±1 % | **RK73H1JRTTD5101F** | KOA | 0603 | 0.1 W at 70 °C; 75 V; ±100 ppm/°C; anti-sulfur; AEC-Q200 | CC Rd (R1, R2); SD_MODE series (R8, changed from 2.2 kΩ) |
| R3, R9 | 1.02 kΩ ±1 % | **RK73H1JRTTD1021F** | KOA | 0603 | as above | eFuse RILM (R3); LED resistor (R9, changed from 1.5 kΩ) |
| R4 | 220 kΩ ±1 % | **RK73H1JRTTD2203F** | KOA | 0603 | as above | eFuse EN divider, top (changed from 200 kΩ) |
| R5, R7 | 100 kΩ ±1 % | **RK73H1JRTTD1003F** | KOA | 0603 | as above | EN divider, bottom (R5); backlight gate pull-down (R7) |
| RN1 → 4 single resistors | 2.7 kΩ ±1 % | **RK73H1JRTTD2701F** | KOA | 0603 | as above | Keypad column pull-ups, as four singles instead of one array |
| R6a–R6d | 130 Ω ±1 % | **RK73H2BTTD1300F** | KOA | 1206 | 0.25 W at 70 °C; 200 V; ±100 ppm/°C; AEC-Q200; **not** anti-sulfur | Backlight ballast, one per LED cathode |
| D1 | Red LED (AlGaInP, 630 nm dominant) | **APT1608SURCK** | Kingbright | 0603 (1.6 × 0.8 × 0.75 mm) | Vf ≤ 2.5 V at 20 mA; IF ≤ 30 mA; −40 to +85 °C | Power indicator from 3.3 V through R9 |

Counts:

| | Draft | This selection |
|---|---|---|
| Distinct MPNs | 14 lines (5 capacitor types, 8 resistor types, 1 LED) | **11** (4 capacitor, 6 resistor, 1 LED) |
| Makers and series | open | 3 makers, 4 series: Murata GCJ, KOA RK73H-RT, KOA RK73H, Kingbright APT1608 |
| Placements | 24 (10 capacitors, 13 resistor parts with the array as one, 1 LED) | **27** (10 capacitors, 16 resistors, 1 LED) |

The three extra placements are the pull-up array becoming four single resistors (section 4.5).

## 2. Three choices that shape the table

### 2.1 Soft-termination capacitors (Murata GCJ) instead of standard ones

- The main board carries 16 tactile switches that are pressed all day and a USB-C socket that is plugged and unplugged.
  Both bend the board. A bent board cracks ceramic capacitors, and a cracked capacitor usually fails as a short.
- C1 is the worst place for that: it is on VBUS before the eFuse, so only the charger limits the current into a crack.
  C2 and C5 are behind a 2 A limit, C3 and C4 behind the buck's limit.
- Murata's standard GRM parts are tested to 1 mm of board flex (for example GRM31CR71E106KA12-01CA p.4, test 11). The
  GCJ parts chosen here are tested to **5 mm** (each GCJ sheet p.6, test 22 "Board Flex").
- Cost: about ₹300 more per board at single-unit prices than the same values in GRM (section 6). Cost is fourth in the
  owner's order; reliability and safety are first.
- Murata's consumer soft-termination series (GRJ) is not an option. DigiKey India (read 25 Dec 2026) lists the GRJ
  parts for 10 µF 25 V, 22 µF 16 V, 4.7 µF 50 V in 1210 and 0.1 µF 100 V as "Not For New Designs" or "Last Time Buy".
  Only the 4.7 µF 50 V 1206 part (GRJ31CR71H475KE11) is still Active, with 4 660 pieces. A series that is being
  withdrawn is a poor base for a new board.
- One thing to know: the GCJ sheets name automotive and medical equipment as the "specific applications" (each sheet
  p.1). Consumer equipment is not in that list. Technically the part exceeds the consumer part. Whether the wording
  matters commercially is the owner's call (section 9).

### 2.2 Anti-sulfur resistors (KOA RK73H-RT) for every 0603 resistor

- A thick-film chip resistor has a silver inner electrode. Sulfur in the air turns it into silver sulfide and the
  resistor goes open. It takes years and gives no warning.
- This product sits on an Indian shop counter in an enclosure with 16 key openings and a speaker grille. Sulfur sources
  are ordinary there: city air, rubber bands, incense and firecracker smoke, drains.
- An open resistor here stops the product: no Rd means no power from a Type-C charger; open RILM shuts the eFuse off
  (TPS2595 SLVSE57C p.7, "RILM = Open … 0 A"); an open EN divider turns it off or over-stresses EN; an open pull-up
  kills a keypad column.
- The anti-sulfur version costs about ₹3 more per resistor at single-unit prices. So general-purpose thick film is not
  adequate for these positions, and anti-sulfur is justified.
- AEC-Q200 is not a requirement for a shop counter. It comes with this KOA series at no extra cost.
- KOA's test for the series: 500 hours in oil with 3.5 % sulfur at 105 °C, change within ±5 % (RK73-RT p.4).
- The exception is R6 (section 4.4): no anti-sulfur 130 Ω 1206 can be bought in small quantities in India today.

### 2.3 0603 kept for small parts even though 0402 is now allowed

- 0603 resistors carry 0.1 W and 75 V; the worst case here is 81 mW (section 4.1).
- One 0603 0.1 µF 100 V part can be used on every rail. 0402 parts of this value come at lower voltage ratings (a
  general remark; no 0402 part was assessed).
- Nothing on this board needs the smaller size.

## 3. Capacitors

### 3.1 How effective capacitance is worked out

Effective capacitance = nominal × tolerance × change with DC voltage and temperature × ageing.

- **Tolerance** (−10 %) is guaranteed.
- **Change with voltage and temperature** is Murata's own characteristic data for the exact part, from the SimSurfing
  server (section 10). It is **typ**. Murata does not guarantee capacitance under DC bias for any of these parts.
- **Ageing**: Murata states that the capacitance of these parts falls with time and gives no figure (each sheet p.14 or
  p.15, "6. Capacitance Aging"). The 10 % used below is an assumed allowance for ten years, **UNVERIFIED**.
- Temperature corners: −25 °C and 85 °C, the limits of the data. A shop counter is well inside that.

| Part | Condition | Change (typ) | Effective, −10 % tolerance | With 10 % ageing allowance |
|---|---|---|---|---|
| C1, 4.7 µF 50 V | 5.0 V, 25 °C | −1.1 % | 4.18 µF | |
| | 5.5 V, 85 °C | −9.4 % | **3.83 µF** | 3.45 µF |
| | 20 V fault, 85 °C | −36.4 % | 2.69 µF | |
| | Maximum (+10 %, low bias, cold) | +1.5 % | 5.25 µF | |
| C2, C5, 10 µF 16 V | 5.0 V, 25 °C | −24.8 % | 6.77 µF | |
| | 5.5 V, 60 °C | −35.0 % | 5.85 µF | |
| | 5.7 V, 85 °C | −41.8 % | **5.24 µF** | 4.71 µF |
| | Maximum (+10 %, low bias) | +2.1 % | 11.2 µF | |
| C3, C4, 22 µF 25 V X7S | 3.3 V, 25 °C | −0.3 % | 19.7 µF | |
| | 3.43 V, 85 °C | −8.9 % | **18.0 µF** | 16.2 µF |
| | Guaranteed ±22 % limit instead of typ data | −22 % | 15.4 µF | 13.8 µF |
| | Maximum (+10 %, cold) | +3.5 % | 25.0 µF | |
| C6–C10, 0.1 µF 100 V | 3.43 V, 85 °C | −6.6 % | 0.084 µF | |
| | 5.7 V, 85 °C | −7.7 % | 0.083 µF | |

### 3.2 C1: VBUS, before the eFuse

- **Worst-case voltage:** 5.5 V normal (Type-C R2.0 p.226); 20 V with a faulty adapter, which is also the eFuse's
  absolute maximum (TPS2595 SLVSE57C p.5).
- **Rating:** 50 V, so 2.5 × margin at 20 V and 9 × at 5.5 V. Plugging a cable into a ceramic capacitor can ring to
  about twice the source voltage; 50 V also covers that at 20 V.
- **Upper limit:** a sink may show at most 10 µF on VBUS (Type-C R2.0 Table 4-3, p.142). C1 is at most 5.25 µF.
- **Lower limit:** TI asks for more than 0.1 µF when the supply is more than a few inches away (SLVSE57C section 10,
  p.33), and at least 0.01 µF between IN and GND close to the pins (section 11.1, p.34). C1 gives at least 3.4 µF. It
  has to sit next to the eFuse IN pin to count as that decoupling.
- **Why 1210:** the GCJ series has no 4.7 µF 50 V part in 1206 (Murata's catalogue search and DigiKey both return
  none). The 1206 GCJ part is 25 V, which is only 1.25 × at 20 V.
- Height: 2.8 mm maximum, lower than the Wi-Fi module.

### 3.3 C2 and C5: the 5 V rail after the eFuse

- **Worst-case voltage:** 5.7 V, the top of the eFuse clamp (SLVSE57C p.7). Rating 16 V, so 2.8 × margin.
- **C2, buck input.** TI: "For most applications, 10 µF is sufficient and is recommended" (TPS6216x SLVSAM2E section
  9.2.2.5.2, p.16). That is a nominal value. TI gives no minimum effective value, so there is no datasheet number to
  test against. The part delivers 6.8 µF at 5 V and at least 5.2 µF at the worst corner.
  - For comparison, TI's own parts list uses "10 µF, 25 V, Ceramic, 0805" (p.17). Murata's part of that description
    (GRM21BZ71E106KE15) keeps about 2.7 µF at 12 V (**typ**). This design gives its buck about twice that at the
    worst corner.
- **C2 also covers Espressif's** "at least 10 µF capacitor at the main power entrance" (ESP32-S3 hardware design
  guidelines, 14 Dec 2026, p.8).
- **C5, amplifier.** "Bypass VDD with a 0.1 µF and 10 µF capacitor to GND" (MAX98357A Rev 16, p.33). No minimum
  effective value is given. Same part as C2.
- **Why 10 µF and not more on this rail:** the eFuse's dVdt pin is open, so the output rises at 21.9 V/ms (**typ**,
  SLVSE57C p.8; no maximum is given). Charging current = C × slew rate: 22.4 µF maximum × 21.9 V/ms = 0.49 A (**typ**),
  falling to 0.33 A as the capacitors lose capacitance near 5 V. A 500 mA charger can supply that. Two 22 µF parts would
  roughly double it.
- **Why the 16 V 1206 part and not the 25 V 1210 soft-termination part** (GCJ32ER71E106KA18L, 136 481 in stock):
  Murata publishes no characteristic data for the 25 V part, so its capacitance at 5 V cannot be shown on paper.

### 3.4 C3 and C4: the 3.3 V rail

- **Worst-case voltage:** 3.43 V (draft section 5.4). Rating 25 V. A buck failure that puts the full 5.7 V on this rail
  is still under a quarter of the rating.
- **What the buck needs** (SLVSAM2E Table 2, p.14): with 2.2 µH, the output values 10, 22, 47, 100 and 200 µF are
  proven stable; 22 µF is "the standard value and recommended for most applications". The table values are nominal,
  with "variations of typically ±20 %" assumed. So the proven range of real capacitance runs from 8 µF (10 µF − 20 %)
  to 240 µF, and the standard point is 17.6–26.4 µF.
- **C3 alone:** 18.0–25.0 µF from Murata's data, 16.2 µF with the ageing allowance, 13.8 µF on the guaranteed ±22 %
  limit with ageing. Every figure is inside the proven range, and the data-based figures sit on the standard point.
- **C3 + C4 + the module's own capacitors** (about 11 µF: the module schematic shows 10 µF, 1 µF and 0.1 µF parts,
  WROOM-1 v1.8 p.39; which of them sit on the 3V3 pin was not traced, so 11 µF is an upper estimate): about
  32–61 µF. That spans the proven 22 µF and 47 µF points and is far below 240 µF.
- **What the module needs:** 22 µF + 0.1 µF at the 3V3 pin (WROOM-1 v1.8 peripheral schematic, p.41). C4 and one of
  C6–C10 are those two parts.
- **Why X7S and not X7R.** The brief prefers X7R. The only X7R 22 µF soft-termination part (GCJ32ER71C226KE01L, 16 V)
  has 83 pieces in stock in India. The X7S part has 48 962. X7S covers the same −55 to 125 °C range with a looser
  guaranteed limit (±22 % against ±15 %), and its measured loss under bias is smaller: −0.5 % at 3.43 V against −5.8 %
  for the X7R part (both **typ**). On the guaranteed limits the two come out within 0.5 µF of each other.
- Height: 2.85 mm maximum, lower than the Wi-Fi module.

### 3.5 C6–C10: 0.1 µF

| Position | Requirement | Source |
|---|---|---|
| Module 3V3 pin | 0.1 µF beside the 22 µF | WROOM-1 v1.8 p.41 |
| Amplifier VDD | 0.1 µF beside the 10 µF | MAX98357A Rev 16 p.33 |
| Reset supervisor VDD | "minimum 0.1 µF ceramic capacitor as close to the VDD pin as possible" | TLV803E SLVSES2J p.24 |
| LCD VDD and VDDI | No figure in the Newhaven sheet (rev 11); 0.1 µF each is ordinary practice | none |

- Effective value at least 0.083 µF on any rail. None of the four sources gives a minimum effective value.
- Rating 100 V: the same part can also be placed on VBUS if the layout wants a small capacitor right at the eFuse IN
  pin.
- The exact count is fixed at the schematic. The part is the same for all.

## 4. Resistors

Allowance used for every KOA resistor: ±1 % tolerance, ±100 ppm/°C over 60 °C (±0.6 %), and ±2 % drift over life (KOA's
limit for endurance and for moisture, RK73-RT p.4). That gives **±1.6 % when new** and **±3.6 % at end of life**. All
0603 values fall in the 1.02 kΩ–1 MΩ row: 0.1 W, ±100 ppm/°C, 75 V working voltage (RK73-RT p.2).

### 4.1 R1, R2: CC pull-down (Rd), 5.1 kΩ

- Type-C R2.0 Table 4-25 (p.236): only a ±10 % resistor to ground "can detect power capability". A ±20 % one cannot.
- End of life: 4.92–5.28 kΩ, against the allowed 4.59–5.61 kΩ. Pass.
- Power: 2.04 V maximum on the pin gives 0.8 mW. If CC is shorted to a 20 V VBUS, 81 mW, still under 0.1 W.

### 4.2 R3: eFuse current limit (RILM), 1.02 kΩ

- RILM = 2000 / (ILIMIT − 0.04) (SLVSE57C Eq. 4, p.21). 1.02 kΩ gives 2.00 A. The draft value is correct.
- 1.02 kΩ is inside the allowed 487–5000 Ω (p.5).
- TI tests three points (p.7): 487 Ω gives 3.87 / 4.17 / 4.42 A; 1780 Ω gives 1.09 / 1.17 / 1.24 A; 4420 Ω gives
  0.46 / 0.49 / 0.52 A. The widest spread is −7.2 % and +6.1 %. There is no tested point between 1.24 A and 3.87 A, so
  the figures below are an **interpolation, not a guarantee**.

| | Minimum | Nominal | Maximum |
|---|---|---|---|
| Resistor ±1 % | 1.84 A | 2.00 A | 2.14 A |
| Resistor at end of life (±3.6 %) | **1.79 A** | 2.00 A | 2.20 A |

- The minimum stays above the 1.40 A worst-case load (draft section 5.6).
- The draft's "±7.5 % accuracy class" is close but is not a datasheet figure, and it left out the resistor's own
  tolerance.

### 4.3 R4, R5: eFuse EN/UVLO divider, 220 kΩ over 100 kΩ

Limits (SLVSE57C): EN recommended 0–6 V and absolute maximum 7 V (p.5); turn-on threshold 1.13–1.27 V, turn-off
1.03–1.17 V (p.8); EN leakage ±0.1 µA (p.8).

| | Draft 200 k / 100 k, ±1 % | Draft, end of life | **220 k / 100 k, ±1 %** | **220 k, end of life** |
|---|---|---|---|---|
| EN at VBUS 18 V (limit 6 V) | **6.08 V, over** | 6.29 V, over | 5.70 V | 5.91 V |
| EN at VBUS 20 V (limit 7 V) | 6.76 V | **6.99 V, no margin** | 6.34 V | 6.56 V |
| Turn-on (must be below 4.75 V) | 3.35–3.86 V | 3.23–4.00 V | 3.57–4.12 V | 3.44–4.27 V |
| Turn-off (must be below 4.0 V) | 3.05–3.56 V | 2.95–3.69 V | 3.25–3.80 V | 3.14–3.94 V |

- 4.75 V is the lowest no-load charger voltage and 4.0 V the lowest at 3 A (Type-C R2.0 p.226).
- 240 kΩ would push the turn-off maximum above 4.0 V, so 220 kΩ is the largest standard value that works.
- Divider current at 5 V: 15.6 µA, 156 times the leakage. Leakage moves the threshold by 22 mV at VBUS.
- R4 sees 13.8 V and 0.9 mW at 20 V.

### 4.4 R6a–R6d: backlight ballast, 130 Ω 1206

| Rail | LED Vf | Per LED | Total | Power per resistor |
|---|---|---|---|---|
| 5.7 V | 2.6 V (the draft's estimate, **UNVERIFIED**) | 24.2 mA | 96.9 mA | 75 mW, 30 % of rating |
| 5.7 V | 2.5 V (0.1 V lower, as a sensitivity check) | 25.0 mA | 100.1 mA | 80 mW, 32 % |
| 5.0 V | 2.8 V | 17.2 mA | 69 mA | 38 mW, 15 % |

- Resistor taken at its low limit when new (−1.6 %). The draft's 95 mA used the nominal 130 Ω.
- Newhaven gives Vf only at 160 mA total: 2.8 / 3.1 / 3.4 V (rev 11, p.7). The figure at 24 mA per LED is not
  published.
- Rating 0.25 W up to 70 °C ambient (RK73H p.2). Worst-case load is a third of that.
- If one LED fails short, its resistor takes 254 mW, which is 101 % of the rating. That is a double fault and the part
  is at its rating, not far beyond it.
- **Not anti-sulfur.** RK73H2BRTTD1300F is the anti-sulfur version and fits the same pads, but DigiKey India sells it
  only as a full reel of 5 000 (₹16 140). Nine other sulfur-resistant or automotive 130 Ω parts in 1206 and 0805 were
  also non-stock, and the 0603 version (RK73H1JRTTD1300F) is not listed. An
  open R6 costs one of four backlight LEDs, which dims the screen and does not stop the product. Swap to the RT part
  when it can be bought (**UNVERIFIED** at Mouser and element14).

### 4.5 Keypad column pull-ups: four single 2.7 kΩ resistors in place of array RN1

- Omron rates the B3W contact for "1 to 50 mA, 3 to 24 VDC" (B3W A075-E1-08, p.2). The pull-up must push at least
  1 mA through a pressed key.
- The draft's 1.17 mA minimum assumed the row pin pulls all the way to 0 V. The module guarantees only
  VOL ≤ 0.1 × VDD (WROOM-1 v1.8 Table 6-3, p.27).

| | Minimum current | Maximum current |
|---|---|---|
| Draft figure (row at 0 V) | 1.17 mA | 1.28 mA |
| With VOL at its limit, ±1 % | **1.05 mA** | |
| With VOL at its limit, end of life | **1.02 mA** | 1.32 mA |

- It passes, with 2–5 % margin. A 5 % resistor would fail, so 1 % is required.
- **Why not an array:** the anti-sulfur 1 % array (Yageo AF164-FR-072K7L) and the plain 1 % array (Yageo
  YC164-FR-072K7L) are both non-stock at DigiKey India (the plain one is sold only as a reel of 5 000, with 18 weeks
  lead time). An open pull-up kills a keypad column, so this position gets the anti-sulfur part. Four singles of the
  same series add three placements and no new series.

### 4.6 R7: backlight gate pull-down, 100 kΩ

- AO3400A gate leakage is at most 100 nA (rev 3.1, p.2). Through 100 kΩ that is 10 mV, far below the 0.65 V minimum
  threshold (p.2). The backlight stays off while the MCU is in reset.
- When the GPIO drives high, R7 draws 34 µA.

### 4.7 R8: SD_MODE series resistor, 5.1 kΩ (draft: 2.2 kΩ)

- Maxim asks for "a small resistance (~2 kΩ) in series with SD_MODE to limit the current" when the driving logic can
  be above the amplifier's supply (MAX98357A Rev 16, p.17).
- SD_MODE has a 92–108 kΩ pull-down and must be above 1.5 V for normal (left-channel) operation (p.7).
- With 5.1 kΩ at end of life: 0.8 × 3.18 V × 92 / (92 + 5.28) = **2.41 V**, 0.9 V above the 1.5 V limit. With 2.2 kΩ
  it is 2.48 V.
- Fault current into the pin: 0.70 mA at most, against 1.62 mA with 2.2 kΩ. The limit is 20 mA (p.4).
- So 5.1 kΩ meets the same limits and removes one part number. If the lead wants to stay at Maxim's suggested value,
  RK73H1JRTTD2201F is in stock (22 123, ₹12.16) at the cost of one more part number.

### 4.8 D1 and R9: power LED, 1.02 kΩ (draft: 1.5 kΩ)

- LED: Kingbright APT1608SURCK (Spec DSAD0926, Rev V.22A, p.1–2). Forward voltage 1.95 V **typ**, **2.5 V maximum** at
  20 mA, with a stated measurement tolerance of ±0.1 V. Brightness 120 mcd minimum, 230 mcd **typ** at 20 mA. Maximum
  current 30 mA.

| Corner | Calculation | Current |
|---|---|---|
| Minimum | (3.18 − 2.5) / 1.057 kΩ | 0.64 mA (0.55 mA if the 0.1 V measurement tolerance is added) |
| Typical | (3.3 − 1.75) / 1.02 kΩ | 1.5 mA (**typ**) |
| Maximum | (3.43 − 1.5) / 0.983 kΩ | 2.0 mA |

- The minimum is pessimistic: 2.5 V is the limit at 20 mA, and the voltage at 1 mA is lower.
- Kingbright gives no minimum forward voltage. The 1.5 V in the maximum row is an assumed floor; even at 0 V across
  the LED the current is 3.5 mA, far below the 30 mA rating.
- **Life:** at most 2 mA, 7 % of the 30 mA rating. At this current the LED is not a wear item.
- **Visibility:** roughly 9 mcd at 1.5 mA and 4 mcd at the minimum, by scaling the 20 mA figures in proportion. That is
  the usual range for an indoor indicator seen up close. It is an estimate from typical behaviour, **not guaranteed**.
- **Why 1.02 kΩ:** it is already on the board as R3, and it gives 50 % more current than 1.5 kΩ.
- **Why red:** the red AlGaInP part is about six times brighter than the green AlGaInP alternative at the same current
  (Lite-On LTST-C190KGKT: 18 mcd minimum at 20 mA). Green from 3.3 V would be dim through 1.02 kΩ and would need its
  own resistor value. If red reads as "fault" to shopkeepers, that is a product decision for the owner; the part
  change is one LED and one resistor value.
- The draft asked for Vf ≤ 2.4 V. This part's limit is 2.5 V. It still leaves 0.68 V across R9 at the lowest rail.

## 5. MPN decode

Each code is checked against the maker's own numbering table.

### 5.1 Murata (part-numbering sheet of 24 Sep 2026, p.1–4, and each part's own sheet p.2)

| Field | Code table | C1 | C2, C5 | C3, C4 | C6–C10 |
|---|---|---|---|---|---|
| Full MPN | | GCJ32ER71H475KA12L | GCJ31CR71C106KA15K | GCJ32EC71E226KE02L | GCJ188R72A104KA01D |
| 1 Series | p.1 | GCJ = soft termination, automotive | GCJ | GCJ | GCJ |
| 2 Size L × W | p.2 | 32 = 3.2 × 2.5 mm (1210) | 31 = 3.2 × 1.6 mm (1206) | 32 = 1210 | 18 = 1.6 × 0.8 mm (0603) |
| 3 Thickness | p.2 | E = 2.5 mm | C = 1.6 mm | E = 2.5 mm | 8 = 0.8 mm |
| 4 Temperature characteristic | p.3 | R7 = X7R, ±15 % | R7 = X7R | C7 = X7S, ±22 % | R7 = X7R |
| 5 Rated voltage | p.4 | 1H = 50 V | 1C = 16 V | 1E = 25 V | 2A = 100 V |
| 6 Capacitance | p.4 | 475 = 47 × 10⁵ pF = 4.7 µF | 106 = 10 µF | 226 = 22 µF | 104 = 0.1 µF |
| 7 Tolerance | p.4 | K = ±10 % | K | K | K |
| 8 Individual code | p.4 | A12 (Murata control code) | A15 | E02 | A01 |
| 9 Packaging | p.4 and part sheet p.2 | L = 180 mm reel, embossed, 1 000 | K = 330 mm reel, embossed, 6 000 (L = 180 mm, 2 000) | L = 180 mm reel, 1 000 | D = 180 mm reel, paper, 4 000 |
| Part sheet confirms | p.2 | 1210, X7R, 4.7 µF, 50 V | 1206, X7R, 10 µF, 16 V | 1210, X7S, 22 µF, 25 V | 0603, X7R, 0.1 µF, 100 V |

C2 and C5 are listed with the K reel code because that is the one with stock in India (7 861 against 657 for L). The
component is identical.

### 5.2 KOA (RK73-RT p.1 "ordering information"; RK73H p.1 for R6)

| MPN | Type | Size | Characteristic | Termination | Packaging | Resistance | Tolerance |
|---|---|---|---|---|---|---|---|
| RK73H1JRTTD5101F | RK73H | 1J = 0603 | R = anti-sulfur | T = Sn | TD = 4 mm pitch punched paper | 5101 = 510 × 10¹ = 5.1 kΩ | F = ±1 % |
| RK73H1JRTTD1021F | RK73H | 1J | R | T | TD | 1021 = 102 × 10¹ = 1.02 kΩ | F |
| RK73H1JRTTD2203F | RK73H | 1J | R | T | TD | 2203 = 220 × 10³ = 220 kΩ | F |
| RK73H1JRTTD1003F | RK73H | 1J | R | T | TD | 1003 = 100 × 10³ = 100 kΩ | F |
| RK73H1JRTTD2701F | RK73H | 1J | R | T | TD | 2701 = 270 × 10¹ = 2.7 kΩ | F |
| RK73H2BTTD1300F | RK73H | 2B = 1206 | none = standard | T = Sn | TD | 1300 = 130 × 10⁰ = 130 Ω | F |

RK73H uses three significant figures and a multiplier; "R" marks a decimal point only below 100 Ω.

### 5.3 Kingbright

APT1608SURCK is a single part number with no option suffix. The datasheet is titled with it and its selection guide
(p.1) lists it as Hyper Red (AlGaInP), water clear. Packing is 2 000 per reel (p.1).

### 5.4 Package against footprint

| Part | Body from the datasheet | Maker's land pattern |
|---|---|---|
| GCJ 0603 | 1.6 ±0.2 × 0.8 ±0.1 × 0.8 ±0.1 mm | a 0.6–0.8, b 0.6–0.7, c 0.6–0.8 mm (sheet p.26) |
| GCJ 1206 | 3.2 ±0.3 × 1.6 ±0.3 × 1.6 ±0.3 mm | a 1.9–2.1, b 1.0–1.3, c 1.7–1.9 mm (p.27) |
| GCJ 1210 | 3.2 ±0.4 × 2.5 ±0.3 × 2.5 ±0.3 mm (C3, C4 width and height +0.35 / −0.3) | a 2.0–2.4, b 1.0–1.2, c 1.8–2.3 mm (p.27) |
| KOA 0603 | 1.6 ±0.2 × 0.8 ±0.1 × 0.45 ±0.1 mm (RK73-RT p.1) | none in the sheet; standard 0603 |
| KOA 1206 | 3.2 ±0.2 × 1.6 ±0.2 × 0.6 ±0.1 mm (RK73H p.1) | none in the sheet; standard 1206 |
| LED | 1.6 × 0.8 × 0.75 mm | drawing on p.1 |

The GCJ bodies have wider tolerances than standard parts, so the footprints should follow Murata's table and not a
generic 1206 or 1210 pattern. All GCJ parts are reflow only (each sheet p.2).

## 6. Stock and price in India

Read 25 Dec 2026. Prices are for 1 / 10 / 100 pieces on cut tape, before tax.

| MPN | DigiKey India stock | Price (₹) | Status, lead time | DigiKey number |
|---|---|---|---|---|
| GCJ32ER71H475KA12L | 72 080 | 73.91 / 46.22 / 31.96 | Active, 21 weeks | 490-5850-1-ND |
| GCJ31CR71C106KA15K | 7 861 (…KA15L: 657) | 51.46 / 31.16 / 20.81 | Active, 21 weeks | 490-GCJ31CR71C106KA15KCT-ND |
| GCJ32EC71E226KE02L | 48 962 | 176.83 / 117.32 / 86.61 | Active, 21 weeks | 490-GCJ32EC71E226KE02LCT-ND |
| GCJ188R72A104KA01D | 1 473 245 | 17.78 / 9.92 / 6.12 | Active, 21 weeks | 490-13420-1-ND |
| RK73H1JRTTD5101F | 5 622 | 12.16 / 5.80 / 3.13 | Active, 7 weeks | not recorded |
| RK73H1JRTTD1021F | 8 745 | 12.16 (1 piece; other breaks not read) | status not recorded | not recorded |
| RK73H1JRTTD2203F | 81 943 | 12.16 (1 piece) | status not recorded | not recorded |
| RK73H1JRTTD1003F | 34 815 | 12.16 (1 piece) | status not recorded | not recorded |
| RK73H1JRTTD2701F | 8 777 | 12.16 (1 piece) | status not recorded | not recorded |
| RK73H2BTTD1300F | 40 285 | 9.36 / 3.84 / 1.96 | Active, 7 weeks | not recorded |
| APT1608SURCK | 2 472 000 | 19.65 / 13.47 / 9.37 | Active, 7 weeks | 754-1123-1-ND |

Cost of these lines per board at single-unit prices: about **₹822** (capacitors ₹619, resistors ₹183, LED ₹20). The
same capacitor values in standard GRM parts would be ₹318, so soft termination costs about ₹301 per board.

What could and could not be read:

| Seller | Result on 25 Dec 2026 |
|---|---|
| DigiKey India | Readable (WebFetch on the keyword search page; curl gets 403). All figures above |
| Evelta | Readable by curl. Searched all 11 MPNs plus …KA15L: "0 results" for every one |
| LCSC | Not readable. Search and product pages return no stock or price without JavaScript; the API returns 403 / 406 |
| Mouser India | Not readable ("Access Denied" and a captcha) |
| element14 India | Not readable (403 "Access Denied") |
| Robu | Not readable (403, Cloudflare challenge) |
| RS India | Not readable (page shell with no product data) |

So **no second source is confirmed** for any line. DigiKey India is the only seller whose stock was read.

## 7. What was wrong or weak in the draft

| # | Draft | Finding | Corrected |
|---|---|---|---|
| 1 | C3, C4: 22 µF 10 V X7R 0805 | The part exists only at ±20 % (GRM21BZ71A226ME15). It loses 35 % at 3.43 V (**typ**): 11.4 µF at low tolerance, about 8.7 µF with the X7R temperature limit and ageing. That is half the buck's standard 22 µF and only 9 % above the lowest proven point (8 µF) | 22 µF 25 V X7S 1210, 18.0 µF at the worst corner |
| 2 | C5: 10 µF 10 V X7R, size not given | In 0805 (GRM21BR71A106KA73) it loses 53 % at 5 V and 59 % at 5.7 V (**typ**), leaving 3.7 µF, with only 1.75 × voltage margin | Same part as C2 |
| 3 | C1: 4.7 µF 25 V X7R 0805 | The part exists (GRM21BZ71E475KE15). At a 20 V fault it has 1.25 × voltage margin and keeps about 1.1 µF. It is a standard-termination part on unprotected VBUS beside the connector | 4.7 µF 50 V 1210 soft termination |
| 4 | C2: 10 µF 25 V X7R 0805 | The part exists (GRM21BZ71E106KE15) and keeps 5.7 µF at 5 V. Electrically workable; the capacitance gain from the change is small (6.8 µF). Changed for soft termination and to share one part with C5 | 10 µF 16 V 1206 soft termination |
| 5 | R4: 200 kΩ (UP-017) | EN reaches 6.08 V at VBUS 18 V, over the 6 V recommended maximum, and 6.76 V at 20 V (the draft's 6.67 V is the nominal figure). At end of life it reaches 6.99 V against the 7 V absolute maximum | 220 kΩ |
| 6 | RN1: 2.7 kΩ 1 % array, minimum 1.17 mA (UP-016) | The 1.17 mA ignores the row pin's VOL. The guaranteed minimum is 1.05 mA, 1.02 mA at end of life. It passes, narrowly. No 1 % array is stocked in India | Four single 2.7 kΩ anti-sulfur resistors |
| 7 | R3: "about 1.85–2.15 A by the ±7.5 % accuracy class" | Value correct. The datasheet's tested spread is −7.2 % / +6.1 %, and the resistor's own tolerance was left out | 1.84–2.14 A new, 1.79–2.20 A at end of life (interpolated) |
| 8 | R6: 95 mA total at 5.7 V | Used the nominal 130 Ω. With the resistor at its low limit it is 96.9 mA, and 100.1 mA if Vf is 2.5 V instead of the estimated 2.6 V | No part change. The 100 mA figure has no margin left |
| 9 | D1: "Vf ≤ 2.4 V"; R9 1.5 kΩ | The chosen LED's limit is 2.5 V. 1.5 kΩ guarantees only 0.44 mA | 1.02 kΩ, 0.64 mA guaranteed |
| 10 | R8: 2.2 kΩ | Not wrong. 5.1 kΩ meets the same limits and removes a part number | 5.1 kΩ (optional) |
| 11 | C6–C10: 0402 | Not wrong. 0603 100 V lets one part serve every rail | 0603 |

Items 5 and 6 change values recorded in UP-017 and UP-016. Item 5 is a correction; item 6 keeps the value and changes
the package.

## 8. Findings outside the passive list, for the lead

These came up while checking the passives. They are not adopted in the table above.

1. **CC sense into the ADC pins may break an Espressif start-up rule.** The hardware design guidelines (14 Dec 2026,
   p.21) say: "ensure that the voltage on the ADC GPIOs stays at or below 1.4 V or above 2.0 V for the first 5 ms
   after the CHIP_PU voltage rises to 0.75 × VDD during every chip startup."
   - With a 3 A charger, which is the recommended adapter, CC sits at 1.31–2.04 V (Type-C R2.0 Table 4-36, p.241).
     Most of that band is inside the forbidden 1.4–2.0 V. The draft wires CC1 and CC2 straight to GPIO1 and GPIO2.
   - One fix with no new part number: make each Rd from **two 2.7 kΩ resistors in series** and take the ADC from the
     middle. The pin then sees at most 1.02 V. Rd becomes 5.4 kΩ: 5.31–5.49 kΩ new and 5.21–5.59 kΩ at end of life,
     against the 4.59–5.61 kΩ allowed. That is inside the limit with only 0.3 % to spare at the top.
   - A cleaner fix with two new values: 1.8 kΩ over 3.3 kΩ, exactly 5.1 kΩ, pin at most 1.32 V.
   - With the 2.7 kΩ version, R8 could also become 2.7 kΩ and the 5.1 kΩ part number would disappear.
   - The same page asks for a 0.1 µF filter capacitor on each ADC pin. The draft says "CC sensing costs no parts".
2. **eFuse inrush is typical-only.** The 0.49 A charging current in 3.3 rests on a typical slew rate with no stated
   maximum. A capacitor on the dVdt pin (minimum 3 300 pF, SLVSE57C p.5) would fix the slew rate by design. It is one
   more part and is not added here.
3. **C1 placement.** C1 only counts as the eFuse's input decoupling if it is within a few millimetres of the IN pin
   (SLVSE57C p.34).
4. **Layout rule for the capacitors.** Soft termination raises the tolerance to bending; it does not remove the need
   to keep the 1210 and 1206 parts away from the keypad area, the USB-C socket's mounting pads, screw holes and board
   edges.

## 9. Still UNVERIFIED

1. **Second source.** Mouser India, element14 India, LCSC, Robu and RS India could not be read by script. Evelta was
   read and lists none of the parts.
2. **Capacitance under bias is typical data.** Murata guarantees tolerance and the temperature limit, not the change
   with DC voltage. The 10 % ageing allowance is an assumption; Murata gives no figure.
3. **Murata's "specific applications" for GCJ** are automotive and medical. Consumer equipment is not listed. Murata's
   sheet disclaims use outside the listed applications (each sheet p.1 and "Limitation of Applications"). The consumer
   equivalents (GRJ) are being withdrawn.
4. **Murata's sheets are "Reference Sheets"** that say "Please consult the approval sheet before ordering". No approval
   sheet was obtained.
5. **Kingbright revision.** V.22A (8 Apr 2023) is what kingbrightusa.com serves today. kingbright.com could not be
   read (its TLS certificate chain fails verification), so the revision was not cross-checked there.
6. **KOA datasheets carry no document number or revision letter.** They are identified by the dates in their page
   footers.
7. **LED brightness at 0.6–2 mA** is scaled from typical behaviour at 20 mA.
8. **Backlight LED Vf at 24 mA** is the draft's estimate; Newhaven publishes it only at 40 mA per LED.
9. **eFuse current limit at 1.02 kΩ** is interpolated between tested points.
10. **eFuse slew rate** is typical only, so the inrush maximum is not known.
11. **Anti-sulfur R6** (RK73H2BRTTD1300F): stock at Mouser and element14 not checked.
12. **Prices at 10 and 100 pieces** were read for one of the five 0603 resistor values only.
13. **GCJ32ER71E106KA18L** (10 µF 25 V 1210 soft termination, 136 481 in stock) has no published characteristic data,
    so it could not be assessed. If Murata supplies the data it would be a better-stocked choice for C2 and C5.

## 10. Maker characteristic data used

Murata SimSurfing server, queried 25 Dec 2026: `https://ds.murata.com/simserve/characteristics` with
`ReqType=Characteristics`, `chara_type=c_dcbias_capchange`, the part number without its packaging letter plus `#`, and
the temperature in `parameter.tc`. Values are capacitance change in percent against 25 °C and 0 V, at the AC level
shown. All **typ**.

Chosen parts:

| Part | AC | Temp | 0 V | 1.8 V | 3.3 V | 3.43 V | 5.0 V | 5.5 V | 5.7 V | 9 V | 12 V | 15 V | 20 V |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| GCJ32ER71H475KA12 | 1.0 Vrms | −25 °C | 0.7 | 1.5 | 1.1 | 1.0 | 0.0 | −0.4 | −0.6 | −4.4 | −9.0 | −14.6 | −25.0 |
| | | 25 °C | 0.0 | 0.8 | 0.2 | 0.1 | −1.1 | −1.5 | −1.7 | −5.3 | −10.0 | −15.7 | −26.3 |
| | | 60 °C | −4.3 | −3.6 | −4.3 | −4.4 | −5.4 | −5.7 | −5.9 | −9.2 | −14.0 | −20.1 | −31.2 |
| | | 85 °C | −7.8 | −7.5 | −8.1 | −8.2 | −9.1 | −9.4 | −9.6 | −13.3 | −18.7 | −25.2 | −36.4 |
| GCJ31CR71C106KA15 | 1.0 Vrms | −25 °C | −4.3 | −2.1 | −9.9 | −10.8 | −22.9 | −27.0 | −28.6 | −52.3 | −65.8 | −73.8 | |
| | | 25 °C | 0.0 | 2.1 | −9.0 | −10.2 | −24.8 | −29.4 | −31.1 | −54.2 | −65.9 | −72.7 | |
| | | 60 °C | 1.3 | 0.7 | −13.2 | −14.5 | −30.5 | −35.0 | −36.7 | −57.5 | −67.1 | −72.8 | |
| | | 85 °C | −1.0 | −5.7 | −20.3 | −21.6 | −36.3 | −40.3 | −41.8 | −59.2 | −67.2 | −72.3 | |
| GCJ32EC71E226KE02 | 0.5 Vrms | −25 °C | 2.1 | 3.5 | 1.9 | 1.7 | −0.8 | −1.8 | −2.2 | −10.6 | −20.3 | −30.3 | −44.9 |
| | | 25 °C | 0.0 | 1.5 | −0.3 | −0.5 | −3.2 | −4.2 | −4.7 | −13.2 | −23.0 | −33.0 | −47.1 |
| | | 60 °C | −4.2 | −2.9 | −4.6 | −4.8 | −7.5 | −8.5 | −9.0 | −18.5 | −29.1 | −39.1 | −51.3 |
| | | 85 °C | −7.4 | −6.9 | −8.6 | −8.9 | −12.0 | −13.3 | −13.8 | −24.6 | −35.4 | −44.5 | −54.5 |
| GCJ188R72A104KA01 | 1.0 Vrms | −25 °C | 1.2 | 0.6 | 0.2 | 0.2 | −0.3 | −0.5 | −0.6 | −2.6 | −5.1 | −8.2 | −14.4 |
| | | 25 °C | 0.0 | −0.3 | −0.9 | −0.9 | −1.6 | −1.8 | −1.9 | −3.9 | −6.3 | −9.2 | −15.1 |
| | | 60 °C | −2.8 | −3.1 | −3.8 | −3.9 | −4.6 | −4.9 | −5.0 | −6.8 | −9.0 | −11.9 | −18.1 |
| | | 85 °C | −5.3 | −5.9 | −6.6 | −6.6 | −7.3 | −7.6 | −7.7 | −9.4 | −11.7 | −14.9 | −21.5 |

Parts checked and not chosen (25 °C unless stated):

| Part | What it is | 3.43 V | 5.0 V | 5.7 V | 20 V | Why not |
|---|---|---|---|---|---|---|
| GRM21BZ71A226ME15 | Draft C3, C4: 22 µF 10 V X7R 0805, ±20 % | −35.3 | −53.6 | | | Section 7 item 1 |
| GRM21BR71A106KA73 | Draft C5: 10 µF 10 V X7R 0805 | −34.2 | −53.2 | −59.4 | | Section 7 item 2 |
| GRM21BZ71E475KE15 | Draft C1: 4.7 µF 25 V X7R 0805 | −8.4 | −18.6 | −23.3 | −74.0 | Section 7 item 3 |
| GRM21BZ71E106KE15 | Draft C2: 10 µF 25 V X7R 0805 | −20.8 | −36.9 | −43.1 | | Section 7 item 4 |
| GRM31CR71H475KA12 | 4.7 µF 50 V X7R 1206, standard | −1.1 | −2.7 | −3.6 | −34.6 | Standard termination |
| GRM31CR71E106KA12 | 10 µF 25 V X7R 1206, standard | −8.0 | −22.2 | −28.5 (−37.2 at 85 °C) | | Standard termination |
| GRM32ER71E226KE15 | 22 µF 25 V X7R 1210, standard | −6.8 (−12.6 at 85 °C) | −20.1 | | | Standard termination |
| GRM188R72A104KA35 | 0.1 µF 100 V X7R 0603, standard | −0.9 | −1.6 | −1.9 | −14.7 | Standard termination |
| GCJ32ER71C226KE01 | 22 µF 16 V X7R 1210, soft | −5.8 (−10.7 at 85 °C, −12.5 at −25 °C) | −19.1 | | | 83 in stock |
| GCJ32ER70J476KE01 | 47 µF 6.3 V X7R 1210, soft | −25.1 (−34.9 at 85 °C) | −44.1 | | | Heavier derating, dearer, 6.3 V rating |
| GCJ31CR71A226KE01 | 22 µF 10 V X7R 1206, soft | −20.6 (−30.2 at 85 °C) | −39.1 | | | Derates too far; L reel 0 in stock |
| GCJ31CR71E475KA12 | 4.7 µF 25 V X7R 1206, soft | −1.0 | −3.1 | −4.3 | −43.9 | 25 V is only 1.25 × at 20 V |
| GCJ32ER71E106KA18 | 10 µF 25 V X7R 1210, soft | no data published | | | | Section 9 item 13 |

The four standard GRM parts in this table (GRM31CR71H475KA12L, GRM31CR71E106KA12L, GRM32ER71E226KE15L,
GRM188R72A104KA35D) were fully checked and are in stock at DigiKey India (295 746, 54 825, 20 053 and 2 404 162). They
are the fallback if the owner decides against the GCJ series. Their datasheets are not in the repo because they are not
selected.

## 11. Sources

IC and module datasheets, as held in `hardware/main-board/datasheets/`:

- `ti-TPS2595-SLVSE57C.pdf` (revised April 2018)
- `ti-TPS6216x-SLVSAM2E.pdf` (revised May 2017)
- `adi-MAX98357A-MAX98357B-rev16.pdf`
- `ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf`
- `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf`
- `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf`
- `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf`
- `aos-AO3400A-rev3.1.pdf`
- `aratas-omron-B3W-A075-E1-08.pdf`
- USB Type-C Cable and Connector Specification, Release 2.0, August 2019 (not in the datasheet folder; read from a
  temporary copy)

Passive and LED datasheets: `hardware/main-board/datasheets/manifest-passives.md`.
