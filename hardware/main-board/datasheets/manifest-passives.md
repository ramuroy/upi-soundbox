# Datasheet library: main board, passives and indicator LED

Built 25 Dec 2026 for the parts chosen in `docs/research/passives-selection.md` (BOM lines 13b and 15–28). This file
sits beside `manifest.md`, which covers the ICs, connectors and other named parts. The rows here are meant to be merged
into `manifest.md` by whoever owns it.

Rules these files follow (owner's datasheet hard rule, 8 Dec 2026):

- Maker's own document, fetched from the maker's own site.
- The exact orderable part number, every suffix included, can be decoded from the document's own part-numbering or
  ordering table.
- Each file is a real PDF that was opened and read (`pdfinfo`, `pdftotext -layout`). Page numbers are PDF page numbers.
- Files are never overwritten. A new revision is added beside the old file.
- All eight files were downloaded on **2026-12-25** straight into this folder. Each one's SHA-256 matches the copy that
  was read while the parts were being chosen.

## Files

| # | File | MPN(s) and designators | Maker document | Revision and date | Source URL |
|---|---|---|---|---|---|
| 1 | `murata-GCJ32ER71H475KA12-02B.pdf` | **GCJ32ER71H475KA12L** — C1 | Murata reference sheet, document number GCJ32ER71H475KA12-02B (page footer), 31 pages | "-02B"; "specifications … as of Apr.4,2026" (p.2). Murata's catalogue record shows the file last changed 2026-07-15 | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ32ER71H475KA12-02B-EN_PDF_CERAMICCAPACITORSMD |
| 2 | `murata-GCJ31CR71C106KA15-02B.pdf` | **GCJ31CR71C106KA15K** (and …KA15L, the same part on a 180 mm reel) — C2, C5 | Murata reference sheet, GCJ31CR71C106KA15-02B, 31 pages | "-02B"; as of Apr.4,2026; record last changed 2026-07-15 | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ31CR71C106KA15-02B-EN_PDF_CERAMICCAPACITORSMD |
| 3 | `murata-GCJ32EC71E226KE02-01A.pdf` | **GCJ32EC71E226KE02L** — C3, C4 | Murata reference sheet, GCJ32EC71E226KE02-01A, 31 pages | "-01A"; as of Apr.4,2026; record last changed 2026-07-15 | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ32EC71E226KE02-01A-EN_PDF_CERAMICCAPACITORSMD |
| 4 | `murata-GCJ188R72A104KA01-02B.pdf` | **GCJ188R72A104KA01D** — C6–C11, C15, C16 | Murata reference sheet, GCJ188R72A104KA01-02B, 30 pages | "-02B"; as of Apr.4,2026; record last changed 2026-07-15 | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/GCJ188R72A104KA01-02B-EN_PDF_CERAMICCAPACITORSMD |
| 5 | `murata-SMD-MLCC-part-numbering-2026-09-24.pdf` | All four Murata MPNs above (code tables) | Murata "Part Numbering" for SMD ceramic capacitors, 4 pages. No document number | PDF created 2026-09-24; record last changed 2026-09-24 | https://pim.murata.com/asset/pim4/ceramicCapacitorSMD/SMD-EN_PDF_CERAMICCAPACITORSMD |
| 6 | `koa-RK73-RT.pdf` | **RK73H1JRTTD5101F** — R1, R2, R8, R34, R35, R36. **RK73H1JRTTD1021F** — R9, R37, R38, R39. **RK73H1JRTTD1003F** — R7, R15–R18. RK73H1JRTTD2203F and RK73H1JRTTD2701F were checked too; the board no longer uses them. Further values: `manifest-design-revision.md` section 3 | KOA Speer "RK73-RT flat chip resistors (anti-sulfuration)", catalogue pages 69–72, 4 pages. No document number | Page footers dated 11/02/26, 10/31/26, 10/23/26 and 1/04/24; PDF created 2026-11-03 | https://www.koaspeer.com/pdfs/RK73-RT.pdf |
| 7 | `koa-RK73H.pdf` | **RK73H2BTTD1300F** — R61–R64 | KOA Speer "RK73H precision 0.5 %, 1 % tolerance thick film chip resistor", catalogue pages 23–24, 2 pages. No document number | Page footers dated 10/26/25 and 01/27/26; PDF created 2026-01-27 | https://www.koaspeer.com/pdfs/RK73H.pdf |
| 8 | `kingbright-APT1608SURCK-V22A.pdf` | **APT1608SURCK** — D1 | Kingbright "APT1608SURCK 1.6 × 0.8 mm SMD Chip LED Lamp", Spec No DSAD0926 / 1203001764, 4 pages | Rev V.22A, 04/08/2023 | https://www.kingbrightusa.com/images/catalog/SPEC/APT1608SURCK.pdf |

## Checksums

| # | File | SHA-256 |
|---|---|---|
| 1 | `murata-GCJ32ER71H475KA12-02B.pdf` | `2542a494c6f8de44ec5ee37aac1e9afa8dec38d8afa3e438dd2479d2430e44d4` |
| 2 | `murata-GCJ31CR71C106KA15-02B.pdf` | `d0355c2a26a28b6221e2477668121ee3b94659fbb28c4735db573e421c63fbd5` |
| 3 | `murata-GCJ32EC71E226KE02-01A.pdf` | `91871897d44eaba9884c3938bd9bf9689543c74a24858db4dd4514c5a8868c27` |
| 4 | `murata-GCJ188R72A104KA01-02B.pdf` | `bcc2ff243086126b3e809bcbf5b4fd8bbfb7ceda042b553ddbe65947c38b574d` |
| 5 | `murata-SMD-MLCC-part-numbering-2026-09-24.pdf` | `7bb33e2cb3583c4ea74aa00be2ce0caa0003b0b8e4289be14f4f3f8690c74c22` |
| 6 | `koa-RK73-RT.pdf` | `925c6c470cfaa2d8718396d3cfd0c31f5aeb19b9f31ff7b15eb1f85dfc9e6449` |
| 7 | `koa-RK73H.pdf` | `6d0d5fe6d06db5ff7617f73a9c5745e2d97ad0eaf983909f764c84b794cb8fc5` |
| 8 | `kingbright-APT1608SURCK-V22A.pdf` | `9e1b5b4425e7251bf67a228b42f881ef87ed5f4088d89dc1bcb74b29789dd156` |

## The check for each file

| # | Exact MPN in the document | Package against footprint |
|---|---|---|
| 1 | p.2 title "GCJ32ER71H475KA12_ (3225M(1210), X7R(EIA), 4.7μF, DC 50V)", where "_" is the package code. p.2 "MURATA Part No. System" shows the example GCJ / 32 / E / R7 / 1H / 475 / K / A12 / **L**. p.2 package table: L = 180 mm reel, 1 000 pieces; K = 330 mm reel, 4 000 pieces | p.2: 3.2 ±0.4 × 2.5 ±0.3 × 2.5 ±0.3 mm, terminals 0.3 mm min, gap 1.0 mm min. Land pattern p.27 (3.2 × 2.5 row). Reflow only |
| 2 | p.2 title "GCJ31CR71C106KA15_ (3216M(1206), X7R(EIA), 10μF, DC 16V)". p.2 part-number example GCJ / 31 / C / R7 / 1C / 106 / K / A15 / L. p.2 package table: L = 180 mm reel, 2 000; **K** = 330 mm reel, 6 000 | p.2: 3.2 ±0.3 × 1.6 ±0.3 × 1.6 ±0.3 mm, terminals 0.3–1.0 mm, gap 1.5 mm min. Land pattern p.27 (3.2 × 1.6 row). Reflow only |
| 3 | p.2 title "GCJ32EC71E226KE02_ (3225M(1210), X7S(EIA), 22μF, DC 25V)". p.2 part-number example GCJ / 32 / E / C7 / 1E / 226 / K / E02 / **L**. p.2 package table: L = 180 mm reel, 1 000; K = 330 mm reel, 4 000 | p.2: 3.2 ±0.4 × 2.5 +0.35/−0.3 × 2.5 +0.35/−0.3 mm, terminals 0.3 mm min, gap 1.0 mm min. Land pattern p.27. Reflow only |
| 4 | p.2 title "GCJ188R72A104KA01_ (1608M(0603), X7R(EIA), 0.1μF, DC 100V)". p.2 part-number example GCJ / 18 / 8 / R7 / 2A / 104 / K / A01 / **D**. p.2 package table: D = 180 mm reel paper tape, 4 000; J = 330 mm reel, 10 000 | p.2: 1.6 ±0.2 × 0.8 ±0.1 × 0.8 ±0.1 mm, terminals 0.2–0.5 mm, gap 0.5 mm min. Land pattern p.26 (1.6 × 0.8 row). Reflow only |
| 5 | Code tables for every field of the four MPNs: series GCJ (p.1); size 18, 31, 32 and thickness 8, C, E (p.2); temperature characteristic R7 = X7R, C7 = X7S (p.3); voltage 1C, 1E, 1H, 2A; capacitance code; tolerance K; packaging L, K, D (p.4) | not applicable |
| 6 | p.1 "ordering information": RK73H / 1J / R / T / TD / four-digit resistance / F. 1J = 0603; R = anti-sulfur; T = Sn; TD = 4 mm pitch punched paper; RK73H resistance = three significant figures + multiplier; F = ±1 %. All five values (1.02 kΩ, 2.7 kΩ, 5.1 kΩ, 100 kΩ, 220 kΩ) are inside the 1J ±1 % range 1.02 kΩ–1 MΩ in E24/E96 (p.2). The document gives the numbering system, not a list of every value | p.1: 1J = 1.6 ±0.2 × 0.8 ±0.1 mm, c 0.3 ±0.1, d 0.3 ±0.1, t 0.45 ±0.1 mm. No land pattern in the sheet |
| 7 | p.1 "ordering information": RK73H / 2B / (no characteristic letter = standard) / T / TD / 1300 / F. 2B = 1206; 1300 = 130 Ω; 130 Ω is inside the 2B ±1 % range 10 Ω–1 MΩ (p.2) | p.1: 2B = 3.2 ±0.2 × 1.6 ±0.2 mm, c 0.5 ±0.3, d 0.4 +0.2/−0.1, t 0.6 ±0.1 mm. No land pattern in the sheet |
| 8 | The part number is the document title on every page, and p.1 "Selection guide" lists APT1608SURCK, Hyper Red (AlGaInP), water clear. The part has no option suffix | p.1: 1.6 × 0.8 mm, 0.75 mm thick; package drawing and recommended soldering pattern on p.1 |

## Notes

- **How the Murata links were found.** Murata's product pages need JavaScript. The links come from the catalogue
  service those pages use: a POST to `https://pimapi.murata.com/public/api/pim/v1/products/search` with
  `{"productCategoryId":"ceramicCapacitorSMD","languageRegion":"en-global","pageSize":10,"page":1,"partNum":"<part number without packaging letter>#"}`.
  The reply's `specificationSheetUrl` and `partNumberingUrl` fields hold the links above, with a
  `lastModifiedDatetime` value. Each reply also showed "In Production" for the part.
- **Latest revision.** For Murata, the link the catalogue service returned on 25 Dec 2026 is the current one. For KOA,
  the files are what koaspeer.com served on 25 Dec 2026. For Kingbright, V.22A is what kingbrightusa.com served on
  25 Dec 2026; kingbright.com could not be read (its TLS certificate chain fails verification), so the revision was not
  cross-checked there.
- **Murata sheets are "Reference Sheets".** Each says "Please consult the approval sheet before ordering". No approval
  sheet was obtained.
- **Murata characteristic data** (capacitance against DC voltage and temperature) is not in these PDFs. It comes from
  Murata's SimSurfing server and is tabulated in `docs/research/passives-selection.md` section 10.
- **KOA** documents come from KOA Speer Electronics, KOA's own subsidiary, whose part numbering is the one the
  distributor MPNs use.
- **Not saved:** datasheets of parts that were assessed and not chosen (Murata GRM equivalents, Lite-On and Yageo
  parts). They were read from temporary copies only.
