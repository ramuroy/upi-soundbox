# Main board parts

25 Dec 2026. Parts for the design in `architecture.md`. Reviewed twice on 25 Dec 2026; changes at the end of section 5. Items marked **(OD n)** follow the
recommendation in `owner-decisions.md` n: going ahead as recommended; owner may change it.

- Page numbers are PDF pages of files in `../datasheets/`. "Budget n" is section n of `budget/budget-output.txt`.
- **TYP** marks a figure the maker does not guarantee. Everything else is a stated minimum or maximum.
- Stock is DigiKey India. Dates: **D** = 25 Dec 2026, **O** = 2 Oct 2026. Prices in ₹ for 1 / 10 / 100, before tax.
- D figures came through a page reader, not a manual visit. Check stock again when ordering.
- Every part at every shop, with fallbacks and cost per unit: [`../sourcing/2026-12-25/`](../sourcing/2026-12-25/README.md).

## 1. Semiconductors and module

| Ref | Part (MPN) | Maker, package | Ratings relied on | Worst case here, margin | Stock, price, status |
|---|---|---|---|---|---|
| U1 | **ESP32-S3-WROOM-1-N16** | Espressif, module 18 × 25.5 mm | VDD 3.0–3.6 V, IVDD ≥ 0.5 A supply, VIH 0.75 VDD, VIL 0.25 VDD (`espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` p.27). eFuse writes need VDD ≤ 3.3 V (`espressif-ESP32-S3-v2.2.pdf` p.64) | Rail 3.135–3.239 V: 61 mV under 3.3 V, 135 mV over 3.0 V (budget 3) | O: 591; 582.86 / 504.60; Active |
| U2 | **TPS25974LRPWR** (OD 1) | TI, VQFN-HR 10, 2 × 2 mm | IN 28 V absolute, 2.7–23 V operating (`ti-TPS2597-SLVSGG5D.pdf` p.5); limit 1.55–1.905 A at 3.32 kΩ (p.7); lockout 1.183–1.228 V (p.7) | 26.9 V peak on a live 21 V plug-in with a 4 µH cable, 1.1 V margin (budget 2). Audio peak 1.29 A against 1.50 A (budget 4) | D: 11 634; 162.79 / 119.48 / 96.60; Active; 26 weeks |
| U3 | **TPS629210DRLR** (OD 5) | TI, SOT-583 (DRL) 8 | VIN 3–17 V, 18 V absolute (`ti-TPS629210-SLVSGE0B.pdf` p.4); VFB 0.6 V −1.1/+0.75 % (p.6); switch limit 1.5–2.1 A (p.5) | 5.88 V in, 2.9 × margin. Output 3.135–3.239 V | D: 11 303; 174.02 / – / 103.51; Active |
| U4 | **TLV809EA29DBZR** | TI, SOT-23 | Trip 2.93 V ±2 %, hysteresis ≤ 1.5 %; output ±5 mA (`ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf` p.8, p.6) | Releases by 3.034 V, 101 mV under the lowest rail | O: 8 999; 29.62 / 20.35; Active |
| U5 | **MAX98357AETE+T** | ADI, TQFN-16 | VDD 2.5–5.5 V, 6 V absolute, ±1.6 A absolute (`adi-MAX98357A-MAX98357B-rev16.pdf` p.4) | 5.88 V at the lockout ceiling: 0.12 V under absolute. 1.02 A in the speaker fault | O: 39 357; 389.84 / 294.68; Active |
| U6–U8 | **TPD4E05U06DQAR** | TI, USON-10 | Stand-off 5.5 V, breakdown ≥ 6.5 V, ±12 kV contact (`ti-TPDxE05U06-SLVSBO7O.pdf` p.7, p.6) | Lines at ≤ 3.24 V | O: 340 367; 78.35 / 48.64; Active |
| Q1 | **AO3400A** | AOS, SOT-23 | 30 V, ±12 V gate, threshold ≤ 1.45 V, ≤ 48 mΩ at 2.5 V and 25 °C (`aos-AO3400A-rev3.1.pdf` p.1–2) | 0.124 A, 5.9 V. Gate ≥ 2.30 V | O: 292 013; 49.69 / 30.77; Active |
| D1 | **APT1608SURCK** | Kingbright, 0603 | VF ≤ 2.5 V at 20 mA, IF ≤ 30 mA (`kingbright-APT1608SURCK-V22A.pdf` p.2) | 0.6–1.5 mA | D: 2 472 000; 19.65 / 13.47 / 9.37; Active |

## 2. Magnetics, connectors, display, keys, speaker

| Ref | Part (MPN) | Maker | Ratings relied on | Worst case here, margin | Stock, price, status |
|---|---|---|---|---|---|
| L1 | **DFE252012F-2R2M=P2** | Murata | 2.2 µH ±20 %, ≤ 82 mΩ, 3.3 A saturation (`murata-DFE252012F-spec-JETE243A-0017D-01.pdf` p.2) | 2.27 A peak with the output shorted: 1.45 × | O: 180 353; 23.89 / 19.87. Murata's "recommended: NO" flag is **UNVERIFIED** |
| J1 | **USB4105-GF-A** | GCT | VBUS 5 A together, CC 1.25 A, 48 V, −40 to 85 °C (`gct-USB4105-spec-revA3.pdf` p.2) | 1.98 A: 2.5 × | O: 116 353; 76.44 / 64.59; Active |
| J2 | **54132-4062** | Molex | 0.5 A per contact (`molex-54132-PS-54132-061-revD.pdf` p.1); 20 actuator cycles (p.3) | 0.124 A on the LED-A pin: 4 × | O: 29 613; 236.96 / 201.23; Active |
| J3 | **B2B-XH-A(LF)(SN)**, XHP-2, 2 × SXH-001T-P0.6 | JST | 3 A at AWG 22 (`jst-XH-catalog-eXH-2025-07.pdf` p.1) | 1.02 A | O: 293 978 / 244 319; 9.56 / 9.56. Contact D: Mouser 554 192 |
| DS1 | **NHD-2.8-240320AF-CSXP-F, part revision Rev1B only** (OD 6) | Newhaven | IOVDD ≤ 3.3 V (`newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` p.7); backlight 160 mA TYP, no maximum published | 3.239 V; 124 mA | D: 298, and 1 316 at Mouser; 2 685.16; 18 weeks. Single source |
| SW1–SW16 | **B3W-4150** (OD 2) | Omron/Aratas | 1–50 mA, 3–24 V (`aratas-omron-B3W-A075-E1-08.pdf` p.2); 3 000 000 operations (p.2) | 1.21–1.53 mA, ≥ 3.135 V | D: 599; 113.21 / 96.09 / 79.61; 26 weeks. 599 pieces = 37 boards; Mouser has 1 687 = 105 boards |
| – | Key tops **B32-1310** and colours -1350, -1380, -1330 | Omron/Aratas | Fits the projected plunger (`aratas-omron-B32-A077-E1-08.pdf`) | – | O: 9 470; 35.35 / 31.72 |
| LS1 | **FRS 7 - 8 OHM**, article 2012 (OD 3) | Visaton | 8 W, 88 dB at 1 W/1 m (`visaton-FRS-7-2011-2012.pdf` p.1) | 6.0 W in the worst fault with the coil 20 % low (assumed) | D: 938 (unverified) at 1 668.17; Mouser 120 at 1 700; 11 weeks |

## 3. Capacitors (Murata, soft termination, AEC-Q200) (OD 4)

| Ref | Value | MPN | Rating | Stress, margin | Stock, price (D) |
|---|---|---|---|---|---|
| C1 | 4.7 µF 50 V X7R 1210 | **GCJ32ER71H475KA12L** | 50 V | 26.9 V peak: 1.9 × | 72 080; 73.91 / 46.22 / 31.96 |
| C2, C5 | 10 µF 16 V X7R 1206 | **GCJ31CR71C106KA15K** | 16 V | 5.88 V: 2.7 ×. Effective ≥ 4.71 µF (DC-bias data TYP) | 7 861; 51.46 / 31.16 / 20.81 |
| C3, C4 | 22 µF 25 V X7S 1210 | **GCJ32EC71E226KE02L** | 25 V | 3.24 V. Effective ≥ 13.8 µF each (bias data TYP) | 48 962; 176.83 / 117.32 / 86.61 |
| C6–C11, C15, C16 | 0.1 µF 100 V X7R 0603 | **GCJ188R72A104KA01D** | 100 V | 26.9 V peak at C11: 3.7 × | 1 473 245; 17.78 / 9.92 / 6.12 |
| C12, C13 | 4.7 nF 50 V X7R 0603 | **GCJ188R71H472KA01D** | 50 V (`murata-GCJ188R71H472KA01-02D.pdf` p.2) | TI asks VIN + 5 V = 26 V on dVdt: 1.9 × | 116 173; 13.10; Active |
| C14, C17 | 10 nF 50 V X7R 0603 | **GCJ188R71H103KA01D** | 50 V (`murata-GCJ188R71H103KA01-02D.pdf` p.2) | 6.3 V at C17: 7.9 × | 210 621; 10.29 / 5.80 / 3.46 |

## 4. Resistors

KOA RK73H1J…: 0603, 0.1 W at 70 °C, ±1 %, anti-sulfur, AEC-Q200 (`koa-RK73-RT.pdf`). Allowance used: ±1.6 % new,
±3.6 % at end of life. Susumu RG1608P: 0603, 0.1 %, 25 ppm/°C, allowance ±0.35 %.

| Ref | Value | MPN | Use | Stock, price (D) |
|---|---|---|---|---|
| R1, R2 | 5.1 kΩ 1 % | **RK73H1JRTTD5101F** | USB-C Rd | 5 622; 12.16 / 5.80 / 3.13 |
| R8, R34, R35 | 5.1 kΩ 1 % | same | SD_MODE series; GPIO0 and CSX pull-ups | same |
| R3 | 3.32 kΩ 1 % | **RK73H1JRTTD3321F** | eFuse current limit | 7 019; 12.16 / 5.80 / 3.13 |
| R4 | 499 kΩ 1 % | **RK73H1JRTTD4993F** | eFuse EN divider, top | 5 240; 12.16 / 5.80 / 3.13 |
| R5 | 200 kΩ 1 % | **RK73H1JRTTD2003F** | eFuse EN divider, bottom | 4 250; 11.23 / 5.43 / 2.96 |
| R7, R15–R18 | 100 kΩ 1 % | **RK73H1JRTTD1003F** | Backlight gate pull-down; CC sense dividers | 34 815; 12.16 |
| R9, R37, R38, R39 | 1.02 kΩ 1 % | **RK73H1JRTTD1021F** | LED; IM1/IM2 strap; gate series; CHIP_PU series | 8 745; 12.16 |
| R19, R20, R21 | 22 Ω 1 % | **RK73H1JRTTD22R0F** | USB D+, D−; display clock | 10 463; 12.16 / 5.80 / 3.13 |
| R22–R29 | 49.9 Ω 1 % | **RK73H1JRTTD49R9F** | Keypad line series, 8 | 25 399; 12.16 / 5.80 / 3.13 |
| R30–R33 | 2.2 kΩ 1 % | **RK73H1JRTTD2201F** | Keypad column pull-ups | 22 123; 12.16 / 5.80 / 3.13 |
| R61–R64 | 130 Ω 1 % 1206, 0.25 W | **RK73H2BTTD1300F** (`koa-RK73H.pdf`) | Backlight ballast. 0.129 W worst: 1.9 × | 40 285; 9.36 / 3.84 / 1.96 |
| R101, R102 | 2.7 Ω 5 % 1206, 1 W, pulse type | **SG73P2BTTD2R7J** (`koa-SG73P.pdf` p.1, p.2) | Input damping, two in parallel. 173 W each for 2–4 µs against about 260 W (reference chart) | 5 150; 15.91 / 7.86 / 4.39; Active |
| R11, R13 | 43.2 kΩ 0.1 % | **RG1608P-4322-B-T5** | Lockout divider top; buck feedback top | 583 953; 10.29 / 8.70 / 7.21 |
| R12 | 11.5 kΩ 0.1 % | **RG1608P-1152-B-T5** | Lockout divider bottom | 4 924; 12.16 / 10.39 / 8.62 |
| R14 | 10.0 kΩ 0.1 % | **RG1608P-103-B-T5** | Buck feedback bottom | 377 793; 10.29 / 7.20 / 5.98 |

R61–R64 were R6a–R6d, and R101, R102 were R10a, R10b, until the schematic was drawn: KiCad wants a reference to end
in a number. Older reviews and research use the old names.

Lifecycle: every D part whose status was shown is Active. Status was not recorded for 1.02 kΩ and 100 kΩ.

## 5. Changes from the October draft

| Change | From | To | Cause |
|---|---|---|---|
| U2 | TPS259531DSGR | TPS25974LRPWR | P-M2, P-m1, P-m14, D-m11: 20 V rating, heat while clamping, 13 in stock |
| R3 | 1.02 kΩ | 3.32 kΩ | New eFuse; a value TI tests |
| R4, R5 | 200 kΩ / 100 kΩ | 499 kΩ / 200 kΩ | P-m4; TI asks ≥ 350 kΩ on top above 5 V |
| R11, R12, C13 added | – | 43.2 kΩ / 11.5 kΩ, 10 nF | Over-voltage lockout; C13 stops plug-in ringing from locking out a good charger |
| C12, C14 added | dVdt pin open | 10 nF, 10 nF | P-m3; blanking for the breaker |
| R101, R102, C11 added | C1 alone | 2 × 2.2 Ω with C1, 0.1 µF at IN | P-M2 |
| U3 | TPS62162DSGR | TPS629210DRLR | P-M1, D-M1 |
| R13, R14 added | fixed-output part | 43.2 kΩ / 10.0 kΩ, 0.1 % | P-M1 |
| R15–R18, C15, C16 added | CC wired to the GPIO | 100 kΩ / 100 kΩ, 0.1 µF per pin | P-B1, D-B1, S-8.1 |
| LS1 | PUI AS06608PS-R | Visaton FRS 7 - 8 OHM | D-B2, P-M3, D-m10, D-n9 |
| R19, R20 added | – | 22 Ω | D-M5 |
| R21 added | – | 22 Ω (33 Ω proposed) | D-m6; no new value |
| R22–R29 added | – | 49.9 Ω (47 Ω proposed) | D-M5; 47 Ω has no stock in this series |
| R30–R33 | RN1 array 2.7 kΩ | 2.2 kΩ singles | S-6; and the lower rail left 2.7 kΩ at 0.99 mA, under the 1 mA minimum |
| R34 added | – | 5.1 kΩ (10 kΩ proposed) | D-M4 |
| R35 added | – | 5.1 kΩ (10 kΩ proposed) | D-m4 |
| R37 added | IM1, IM2 direct | 1.02 kΩ (470 Ω proposed) | D-M3 |
| R38 added | – | 1.02 kΩ (470 Ω proposed) | D-m3 |
| R39 added | – | 1.02 kΩ (1 kΩ proposed) | D-m15 |
| C1–C10, R8, R9 | see `docs/research/passives-selection.md` section 7 | selected values | S-1 to S-5, S-9 to S-11 |

After the schematic reviews of 25 Dec 2026:

| Change | From | To | Cause |
|---|---|---|---|
| C17 added | – | 10 nF at U2 EN | SP-M1: the pin passed 6.5 V at a live 20 V plug-in |
| C13, C12 | 10 nF | 4.7 nF | SP-M2: lockout twice as fast. SP-n1: clear of TI's 10 nF limit |
| R101, R102 | 2.2 Ω | 2.7 Ω | SP-m1: about 1 V more margin at plug-in |
| R36 removed | 5.1 kΩ | – | SD-n1: it had no use |

Count: 42 resistors in 14 part numbers, 17 capacitors in 6, 9 semiconductors and one LED, one coil.
