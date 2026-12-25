# Datasheet library: parts added by the design revision

Added 25 Dec 2026 for the parts changed after the two paper reviews (`../design/parts.md`). It extends `manifest.md` and
`manifest-passives.md`. The rules are the same as in `manifest.md`. Page numbers are PDF pages.

All files were downloaded on 2026-12-25 from the maker's own site, opened and read. No login, form or terms.

## 1. New files

| File | Part number(s) and reference | Document, revision, date | Source URL | Exact part number check | Package drawing |
|---|---|---|---|---|---|
| `ti-TPS2597-SLVSGG5D.pdf` | **TPS25974LRPWR** (U2) | TI SLVSGG5D, Nov 2021, revised May 2025, 54 pages | https://www.ti.com/lit/ds/symlink/tps2597.pdf | p.47 orderable table: TPS25974LRPWR, Active, VQFN-HR (RPW) 10, MSL 2, marking 2KSH. Variant table p.3 | RPW0010A, p.51–53 |
| `ti-TPS629210-SLVSGE0B.pdf` | **TPS629210DRLR** (U3) | TI SLVSGE0B, Aug 2021, revised Jan 2022, 51 pages | https://www.ti.com/lit/ds/symlink/tps629210.pdf | p.44 orderable table: TPS629210DRLR, Active, SOT-5X3 (DRL) 8, MSL 1, marking T10C | DRL0008A, p.48–49 |
| `susumu-RG-catalog-partition01.pdf` | **RG1608P-4322-B-T5** (R11, R13), **RG1608P-1152-B-T5** (R12), **RG1608P-103-B-T5** (R14) | Susumu catalogue section "RG series", no document number, 2 pages, PDF dated 2026-01-09 | https://www.susumu.co.jp/common/pdf/n_catalog_partition01_en.pdf | p.1 part-number system: RG, 1608, P (±25 ppm/°C), 3 digits for E-24 or 4 for E-96, B (±0.1 %), T5 (5 000 reel). ±0.1 % covers 47 Ω to 1 MΩ. The sheet lists the code system, not each value | p.1 dimension table, size 1608 |
| `koa-SG73P.pdf` | **SG73P2BTTD2R7J** (R101, R102; 2R2J until the schematic review) | KOA Speer "SG73P", catalogue pages 49–51, no document number, page footers 04/16/26 and 11/25/26 | https://www.koaspeer.com/pdfs/SG73P.pdf | p.1 ordering system: SG73P, 2B, T (Sn), TD, resistance as two figures with R below 10 Ω (2R7), J (±5 %). p.2: 2B, 1 W, 1–270 Ω at ±5 % | p.1 dimension table, 2B (1206) |
| `koa-land-patterns-appendix-B.pdf` | Land patterns of all **RK73H1J…** (0603), **RK73H2BTTD1300F** and **SG73P2BTTD2R2J** (1206) | KOA Speer "Appendix B, pad dimensions", no document number, 4 pages, PDF created 2026-11-16 | https://www.koaspeer.com/pdfs/Appendix_B.pdf | p.1 table, reflow: types RK73 and SG73, sizes 1J (0603) and 2B (1206). The sheet goes by type and size, not by single part numbers | p.1 |
| `murata-GCJ188R71H103KA01-02D.pdf` | **GCJ188R71H103KA01D** (C14, C17) | Murata reference sheet GCJ188R71H103KA01-02D, as of Apr. 4, 2026, 30 pages | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ188R71H103KA01-02D-EN_PDF_CERAMICCAPACITORSMD | p.2 title and part-number table; package letter D = 180 mm reel, 4 000 | p.2; land pattern p.26 |
| `murata-GCJ188R71H472KA01-02D.pdf` | **GCJ188R71H472KA01D** (C12, C13) | Murata reference sheet GCJ188R71H472KA01-02D, as of Apr. 4, 2026, 30 pages | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ188R71H472KA01-02D-EN_PDF_CERAMICCAPACITORSMD | p.2 title and rated value 4700 pF, DC 50 V; package letter D = 180 mm reel, 4 000 | p.2; land pattern p.26 |
| `adi-land-pattern-90-0031-revC.pdf` | Land pattern of **MAX98357AETE+T** (U5) | Maxim (now ADI) "Package land pattern, 16L TQFN, 3x3 mm", 90-0031 rev C, PDF created 2013-03-18, 1 page | https://www.analog.com/media/en/package-pcb-resources/land-pattern/tqfn/90-0031.pdf | The datasheet `adi-MAX98357A-MAX98357B-rev16.pdf` names 90-0031 for package code T1633+4; the drawing lists T1633+4 | The whole sheet |
| `visaton-FRS-7-2011-2012.pdf` | **FRS 7 - 8 OHM**, article 2012 (LS1) | Visaton data sheet FRS 7, articles 2011 (4 Ω) and 2012 (8 Ω), drawing 12.02.2016, sheet © 2023, 1 page | https://www.visaton.de/sites/default/files/dd_product/FRS%207_2011_2012.pdf | p.1: "Art. No. 2012 – 8 Ω" | p.1 drawing: 66.5 mm frame, 75.5 mm hole diagonal, 32 mm deep |

Four figures for LS1 are not on the sheet but on Visaton's product page for article 2012 (read 25 Dec 2026): DC
resistance 7.2 Ω, coil inductance 0.6 mH, maximum power 15 W, temperature −40 to 100 °C.

## 2. Checksums (SHA-256)

| File | SHA-256 |
|---|---|
| `ti-TPS2597-SLVSGG5D.pdf` | `7775b948396dd9fa8c527ac4f133555c4db5eb7857a456b9fea1da2087b9b033` |
| `ti-TPS629210-SLVSGE0B.pdf` | `e8262c1f7cad72f16de2598af403a97ade307146091cc9abc2dea0ba9c62437c` |
| `susumu-RG-catalog-partition01.pdf` | `6f94347f479933c9cc42a094366d61220ad59e3de780bf7aeda067a0a1fbc206` |
| `koa-SG73P.pdf` | `45d0388738b760e854fa1d79d3511a21259625e19cc9bf4a6b9fca1e5fea8a0a` |
| `koa-land-patterns-appendix-B.pdf` | `995f224014c6beecd5ccc580e5cb73bfa85d036a37f32bd3bba2b217f16196db` |
| `murata-GCJ188R71H103KA01-02D.pdf` | `eb2f072ade076e7f238cf840d9bd779da54e035eaa77990254e3532760e20918` |
| `murata-GCJ188R71H472KA01-02D.pdf` | `dd4822690f7001438e6be2a834744e53d366a534b2feba705aa7e36e289ed41d` |
| `adi-land-pattern-90-0031-revC.pdf` | `5661318725986f79e664adb5fd24d80c2b444c1d48d3aa4c1b0d51ebfa53f4c8` |
| `visaton-FRS-7-2011-2012.pdf` | `2fce0f927ac06a25b75ba9206b6ad744640a95d15ad61bcc254d36fda94ceded` |

## 3. New values from files already in the library

| Part number | Reference | File | Check |
|---|---|---|---|
| RK73H1JRTTD3321F, RK73H1JRTTD4993F, RK73H1JRTTD2003F, RK73H1JRTTD2201F, RK73H1JRTTD49R9F, RK73H1JRTTD22R0F | R3; R4; R5; R30–R33; R22–R29; R19–R21 | `koa-RK73-RT.pdf` | Ordering system p.1; ratings table p.2: 1J (0603) at ±1 % covers 10 Ω to 10 MΩ |

## 4. Parts no longer used

The library rule moves a removed part's file to `superseded/`. The TPS6216x file has moved, because that part fails under
every option. The other two stay until the owner's decisions 1 and 3 are final, because each belongs to an option that is
still open.

| File | Part removed | Reason |
|---|---|---|
| `ti-TPS2595-SLVSE57C.pdf` | TPS259531DSGR | Replaced by TPS25974LRPWR: 20 V absolute maximum, and it runs hot while clamping |
| `superseded/ti-TPS6216x-SLVSAM2E.pdf` | TPS62162DSGR | Replaced by TPS629210DRLR: output 3.184–3.432 V breaks the 3.30 V limit |
| `pui-AS06608PS-R-revD.pdf` | AS06608PS-R | Replaced by FRS 7 - 8 OHM: 4 W rating is below the 6 W fault. Keep it while owner decision 3 is open |

## 5. Not checked

- The Susumu and KOA sheets define part numbers by a code system. They do not print each value, so the check is on the
  code, the range and the tolerance.
- KOA's pulse chart (p.2) is marked "reference value obtained from test results". It is not a guaranteed limit.
- Visaton gives no tolerance for the 7.2 Ω and no DC power rating.
