# Can the parts be bought? Check of 25 December 2026

Every part of the main board, for a buyer in India, before layout. Numbers per part and shop: [`stock.csv`](stock.csv).
Stock and prices change daily. Look again on the day of the order.

## 1. Answer

- **Nothing blocks an order today.** Every part number is in stock at a shop that sells to India, for 5 boards and for 50.
- **Every part has more than 900 pieces at its best shop.** The three thinnest are the speaker (938), the display (1 316) and
  the key switch (1 687, which is 105 boards).
- **The speaker is settled:** DigiKey India lists the exact FRS 7 - 8 OHM with 938 in stock (unverified), Mouser India has 120.
- **One question to settle before the assembly order:** PCB Power's pages contradict each other on 0.5 mm pitch leadless parts
  (section 5).
- **Parts for one unit, estimated:** ₹11 700 at 5 boards, ₹9 500 at 50 boards, with duty and GST (section 6).

### Order early

| Part | Why |
|---|---|
| Display NHD-2.8-240320AF-CSXP-F | One maker, 18 weeks. Write "Rev1B only": neither shop page shows the revision |
| Key switch B3W-4150 | 16 a board, 26 weeks. 50 boards need 800: Mouser alone has enough, DigiKey (599) does not |
| Speaker FRS 7 - 8 OHM | One maker, 11 weeks. For 50 boards Mouser's 120 are enough |
| Key tops B32-1310, -1330, -1350, -1380 | 26 weeks. Mouser has no black ones today (27 489 on order); DigiKey has 13 974 |
| TPS25974LRPWR, TPS629210DRLR | Plenty today, but 26 weeks if they run out |

DigiKey is closed on 25 December and says it resumes on 26 December, US Central time.

## 2. How the numbers were read

| Mark in `stock.csv` | Meaning |
|---|---|
| page opened | The shop's page was opened and read directly |
| shop page by script, shop data by script | The shop's own public page or data, read directly |
| page reader (unverified) | A page reader reported the figure. Nobody saw the page itself |

- **Most DigiKey figures are unverified in this sense.** Its bot check stopped direct reading. Three pages were opened directly:
  TPS25974LRPWR, TPS629210DRLR and XHP-2.
- "Lifecycle" is DigiKey's part status: Active for all 41 part numbers. The other shops show none.
- LCSC prices without stock are a guide only.

## 3. The risky parts

Prices in ₹ for 1 / 10 / 100, before tax. DK = DigiKey India, MO = Mouser India.

| Part | Stock | Price | Lead time |
|---|---|---|---|
| Visaton FRS 7 - 8 OHM (2012) | DK 938 (unverified), MO 120 and 675 on 12 March 2027 | DK 1 668 / 1 289 / 1 042; MO 1 700 / 1 319 / 1 066 | 11 weeks |
| NHD-2.8-240320AF-CSXP-F | MO 1 316, DK 298 (unverified) | MO 2 724, from 5 pieces 2 631; DK 2 685 | 18 weeks |
| B3W-4150 | MO 1 687, DK 599 (unverified), element14 337 | MO 116 / 98 / 71 | 26 weeks |
| B32-1310 black | DK 13 974 (unverified), MO 0 | DK 36 / 33 / 30 | 26 weeks |
| B32-1330 yellow | DK 1 845 (unverified), MO 1 258 | MO 27 / 26 / 26 | 26 weeks |
| B32-1350 green | DK 3 236 (unverified), MO 1 720 | DK 38 / 34 / 31 | 26 weeks |
| B32-1380 red | DK 23 112 (unverified), MO 1 071 | DK 36 / 33 / 30 | 26 weeks |
| SXH-001T-P0.6 | MO 554 192, loose from 1 piece | MO 12.42 / 4.68 / 3.92 | 16 weeks |
| XHP-2 | DK 152 670 | DK 9.36 / 5.52 / 4.72 | 22 weeks |
| TPS25974LRPWR | DK 11 634, MO 7 717 | MO 151 / 110 / 86 | 26 weeks |
| TPS629210DRLR | DK 11 303, MO 3 550 | DK 174 / 128 / 104 | 26 weeks |
| 54132-4062 | DK 26 838 (unverified), MO 23 372 | MO 235 / 202 / 172 | 14 to 16 weeks |
| ESP32-S3-WROOM-1-N16 | DK 4 946 (unverified), MO 2 124 | DK 571 / 494 / 431 | 8 weeks |
| DFE252012F-2R2M=P2 | DK 102 060 (unverified), MO 57 799 | MO 24 / 20 / 16 | 17 to 24 weeks |

- **Speaker at Mouser:** listed under the article number 2012. Its data columns say 5 W and 29 mm, which is not what Visaton's
  datasheet says. The name, the article number and the "8-15W" in the description are right.
- **AO3400A:** DigiKey fell from 292 013 in October to 4 420 (unverified). LCSC has 617 350 from the real maker. Twelve other
  makers sell parts under the same number there: buy only Alpha & Omega.
- **TPD4E05U06DQAR:** also sold under the same number by other makers, DigiKey included. Buy only Texas Instruments.
- **element14 India** has the key switch. It does not list the ESP32 module or the two TI power chips.

### The coil's "recommended: NO"

**Not explained.** Murata's page shows DFE252012F-2R2M=P2 as "In Production". The rest of the page is behind an "Agree" box for
its terms, which was not accepted. DigiKey says Active (unverified). Mouser shows no end-of-life notice and expects deliveries
into January 2028. No successor named by Murata was found.

One search result says Murata plans to stop the 10 µH coil of the same series, DFE252012F-100M (unverified). So ask Murata
or a distributor before a large order. For 5 or 50 boards the stock is no concern.

## 4. Fallbacks

"Fits" means the same pads or holes.

| Part | Fallback | Fits | What was checked, what differs |
|---|---|---|---|
| U2 TPS25974LRPWR | TPS25974ARPWR | yes | Same package and functions, but restarts by itself after a fault (`ti-TPS2597-SLVSGG5D.pdf` p.3). MO 43 860 |
| U3 TPS629210DRLR | TPS629210DRLR-ET | yes | Pin-to-pin, −55 to 150 °C (`ti-TPS629210-SLVSGE0B.pdf` p.1, p.3). Its feedback tolerance was not compared. MO 2 199 |
| U1 ESP32-S3-WROOM-1-N16 | ESP32-S3-WROOM-1-N16R2 | yes | Same flash, 85 °C, adds memory the firmware does not need (`espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` p.3). MO 432; Robu ₹449 with GST |
| U1, second choice | ESP32-S3-WROOM-1-N16R8 | yes | Takes IO35 to IO37, which the board leaves free. Only 65 °C (p.3). MO 24 311, Evelta 388 in Mumbai at ₹345 |
| LS1 FRS 7 - 8 OHM | FRS 7 A - 8 OHM (2412) | yes | Visaton: the same speaker with push-on tabs. 8 W, 88 dB, −25 to 100 °C. DK 26 (unverified) |
| LS1, second choice | FRS 7 S - 8 OHM (2018) | likely | 8 W, 61 mm cut-out, but 84 dB: 4 dB quieter. Screw holes not compared. DK 151 (unverified) |
| SW B3W-4150 | B3W-4050 | yes | Same holes, height, force and key tops, **no ground pin**: static no longer goes to ground through the frame (`aratas-omron-B3W-A075-E1-08.pdf` p.1, p.5). DK 90 832 (unverified) |
| B32-13xx key tops | Another colour, such as grey B32-1300 | yes | Same shape (`aratas-omron-B32-A077-E1-08.pdf`). MO 9 784 |
| L1 DFE252012F-2R2M=P2 | DFE252012PD-2R2M=P2 | likely | 84 mΩ, 2.8 A saturation against a 2.27 A peak: 1.23 × instead of 1.45 ×. From DigiKey's page, not a datasheet; pads not compared. DK 9 313 (all unverified) |
| J1 USB4105-GF-A | USB4105-GF-A-120 | yes | Same part with 1.20 mm shell pegs instead of 0.95 mm (`gct-USB4105-drawing-revB4.pdf` p.1). No stock at LCSC, not looked up elsewhere |
| J3 contact SXH-001T-P0.6 | SXH-001T-P0.6N | yes | Same housing, wire AWG 26 to 22 only (`jst-XH-catalog-eXH-2025-07.pdf` p.3). MO 1 400 |
| J2 54132-4062 | Hirose FH12-40S-0.5SH(55) | **board change** | 40 pins, 0.5 mm, bottom contact, 0.3 mm cable, 0.5 A. New footprint and cable position. DK 16 601 (all unverified) |
| DS1 display | none | **board and case change** | No other maker with the same connector and pins was found. Buy the panels first |
| U4 TLV809EA29DBZR | MAX809SEUR+T, a candidate only | not checked | Its datasheet could not be opened. Do not use before checking trip levels and pins. LCSC 26 631 |
| U5, U6 to U8, Q1, D1 | none checked | – | More than 28 000 pieces each across the shops |
| Resistors, capacitors | none checked | – | Standard sizes. Thinnest line: the 5.1 kΩ resistor, five a board, 5 652 pieces for 1 130 boards |

## 5. Board makers

Public pages only; nobody was contacted. The board's own limits are in [`fabrication.md`](../../layout/fabrication.md).

| | PCB Power | Lion Circuits | JLCPCB (China; unverified) |
|---|---|---|---|
| Minimum quantity | None; one board is possible | Assembly none; boards 10 (India-made) or 3 (custom) | 2 |
| Parts from the customer | Yes, all or some | "Partial key" offered, no detail | Yes, from abroad through Hong Kong; fee 2 %, at least 10 USD |
| Leadless parts | QFN yes; **pitch unclear**, see below | X-ray for BGA; no pitch given | 0.35 mm pitch, 0.40 mm in the cheap service; X-ray |
| 4 layers | Yes, up to 24 | Yes | Yes |
| Smallest hole | 0.10 finished, 0.20 tool | 0.25 (custom), 0.35 (India-made) | 0.15 |
| Smallest track | 0.09 outside, 0.125 inside | 0.152 | 0.09 |
| Impedance control | Yes, with ready 50, 90 and 100 Ω build-ups | Not mentioned | Yes, ±10 % |

**PCB Power on our leadless parts:**

- The assembly page allows 0.5 mm pitch on boards up to 250 x 250 mm, and pads at least 0.17 mm apart without a solder dam.
- The design guide says "0.65 mm Pitch for QFN" in one table. In another it allows 0.5 mm QFN, but only up to 150 x 150 mm.
  Our board is 90 x 178 mm.
- Our closest pads are 0.177 mm apart (U5) and 0.20 mm (U2, U3, U6 to U8), measured on the footprints. That is inside the limit.
- VQFN-HR and USON are not named on any page.
- **Ask in writing:** "Do you assemble VQFN-HR 2 x 2 mm, USON 1 x 2.5 mm and TQFN 3 x 3 mm, all 0.5 mm pitch, on a 90 x 178 mm
  board, with X-ray?"

**PCB Power's rules for parts we send:**

- Strips must be in one piece and at least 12 inches long. At the usual 4 mm spacing that is about 76 parts, far more than 5
  boards need.
- For 1 to 50 pieces of a 0603 or 1206 part they want 15 extra. Another page asks for 7 % extra on small parts.
- Keep QFN parts in their original packing. Keep parts of different designators in separate bags.

So for 5 boards, let PCB Power source the resistors and capacitors, or ask them to accept short strips.

**Lion Circuits:** at the time of this check the USB pair used 0.13 mm tracks with 0.12 mm gaps, under their limit of 0.152 mm. The
layout has since moved to 0.16 mm and 0.20 mm, which is inside it. They still publish no impedance control and no pitch limit.

## 6. Cost of one unit, parts only

In ₹. The cheaper of DigiKey India and Mouser India for each line, at the price step for the whole order.

| | 5 boards | 50 boards |
|---|---|---|
| Parts | 8 800 | 7 160 |
| Import duty (estimate) | 1 092 | 909 |
| GST 18 % (estimate) | 1 781 | 1 452 |
| **Total** | **11 672** | **9 521** |
| Total with the assembler's extra parts | 16 824 | 9 683 |

- "Extra parts" follows the strip and spares rules in section 5: at least 80 of every small part. At 5 boards it adds about
  ₹5 150 a unit, which is why PCB Power should source the small parts then.
- **Largest items at 5 boards:** display 2 631, speaker 1 668, 16 switches 1 322, module 571, black key tops 427,
  amplifier 384.
- About half of the 5-board figure rests on DigiKey prices that are unverified in the sense of section 2.
- **Not included:** the board, assembly, case, cable, freight and customs handling. DigiKey ships free from ₹7 000 and charges
  ₹1 200 below that (unverified).

**Basis of the duty.** Rates with surcharge from India's schedule in the
[India-UK trade agreement](https://assets.publishing.service.gov.uk/media/696e3ebf091f0cc41e81a273/CS_India_1.2026_Comprehensive_Economic_Trade_Agreement_3of4.pdf),
January 2026:

| Goods | Tariff line | Duty |
|---|---|---|
| Speaker | 8518 29 | 22 % |
| Display | 8524 | 16.5 % |
| Switches, connectors, ESP32 module | 8536, 8517 62 | 11 % |
| Coil, key tops | 8504 50, 8538 90 | 8.25 % |
| Chips, diodes, transistor, LED, resistors, capacitors | 8542, 8541, 8533, 8532 | 0 |

The choice of tariff line for each part is ours, and later changes to the rates were not checked. 18 % GST is assumed on every
line. A customs broker or the shop's checkout gives the real figure.

**Two ways to avoid customs work:**

- **Lion Circuits** sells every part except the speaker in rupees, delivered in 7 to 10 days. With 18 % GST that is ₹10 670 a unit
  at 5 boards and ₹9 286 at 50, without the speaker. It shows only 599 switches, too few for 50 boards.
- **Mouser India** with a GST business invoice: Mouser pays the duty and adds GST at checkout. It needs a GSTIN and no credit
  card is taken. Who pays the duty comes from search extracts of Mouser's pages (unverified).

## 7. What this changes in the design record

Nothing outside this folder was edited during the check. The lines below were updated in the design record afterwards; the
part supply rules go into `fabrication.md` with the routing.

| File | Says | Now |
|---|---|---|
| `design/owner-decisions.md` 1 | TPS25974ARPWR has no stock until February 2027 | Only at DigiKey. Mouser has 43 860 |
| `design/owner-decisions.md` 6, `design/parts.md` DS1 | 298 displays | Mouser has 1 316 more |
| `design/parts.md` SW1 to SW16 | 599 pieces = 37 boards | Mouser has 1 687 more |
| `design/parts.md` LS1 | Stock unverified | DigiKey 938 (unverified), Mouser 120 |
| `design/parts.md` J3 | Contact stock not checked | Mouser 554 192 |
| `layout/fabrication.md` | No word on part supply | Add the 12-inch strips, the 15 extra parts and the 0.65 mm QFN line |

## 8. Not done

- **TME:** its bot check did not clear. **Rutronik:** not tried.
- **Robu:** only the ESP32 module was searched; it lists the R2 and R8 versions, not the plain N16.
- **Mouser and element14:** the risky parts only, not the resistors, capacitors and other chips.
- **Evelta:** by part number it lists only TPD4E05U06DQAR, without naming the maker.
- **Newhaven:** whether the shops' stock is all Rev1B. Ask the shop.
