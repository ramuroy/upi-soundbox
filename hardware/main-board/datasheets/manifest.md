# Datasheet library: main board

Built 25 Dec 2026 for the named parts chosen in `docs/research/hardware-components.md` (sections 0.1 and 8).
Generic passives (resistors, capacitors) and the indicator LED are not in this pass; they are handled separately and
still need their own rows before the schematic starts.

**The PDF files are not in the public repository** (UP-041), and git ignores them. `python3 fetch.py` gets them again and keeps a file only if its checksum
is the recorded one. Tried on 25 December 2026 from an empty folder: 38 of 47 came by script. The other nine (Analog Devices,
Aratas, Molex) refuse scripts: open the addresses it prints in a browser, save under the given name, run `fetch.py --check`.
The schematic's checks need these files.

Rules this folder follows (owner's datasheet hard rule, 8 Dec 2026):

- Maker's own document, from the maker's site. A copy from anyone else only where the maker publishes none, and the row says so.
- The exact orderable part number, suffix included, is in the document's own ordering, marking or package table.
- Each file is a real PDF that was opened and read. Page numbers below are PDF page numbers (what a PDF viewer shows).
- Files are never overwritten. A new revision is added beside the old file. A removed part's file moves to `superseded/`.
- All files were downloaded on 2026-12-25. No file needed a login, a form or accepted terms.
- No browser was used. Where a maker's site refused every scripted route, the row or section 3 says so.

Status words: **accepted** = the board's part, checked. **reference** = supporting document, not the part's own datasheet.
**design-used** = older edition the research note cited, kept beside the current one.

## 1. Files

| # | Part number(s) and reference | File | Status | Document number, revision, date | Exact part number check | Package and drawing page | Maker status found |
|---|---|---|---|---|---|---|---|
| 1 | ESP32-S3-WROOM-1-N16 (U1) | `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` | accepted | ESP32-S3-WROOM-1 / WROOM-1U Datasheet, v1.8, 2026-03-02 | Exact part number on p. 3 (Table 1-1, ordering code: 16 MB quad flash, no PSRAM, −40 to 85 °C) | Module 18 × 25.5 × 3.1 mm; dimensions p. 42 (Fig. 10-1); land pattern p. 45 (Fig. 11-1) | No NRND or EOL mark on this part (marks are explained on p. 49); listed on Espressif's modules page |
| 2 | ESP32-S3 chip inside U1 | `espressif-ESP32-S3-v2.2.pdf` | reference | ESP32-S3 Series Datasheet, v2.2, 2026-03-05 | Not an orderable for this board | n/a | EOL marks only on ESP32-S3R8V and ESP32-S3R2 (p. 1, p. 13); neither is in the N16 module |
| 3 | ESP32-S3 design rules for U1 | `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf` | reference | ESP Hardware Design Guidelines, ESP32-S3, "Release master", built Dec 14, 2026 | n/a | n/a | Rolling document: it changes without a revision number |
| 4 | NHD-2.8-240320AF-CSXP-F (DS1) | `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` | accepted | Product Specification, document Rev 11, 11/23/2026; part revision 1B | Exact part number in the title (p. 1) and the drawing title block (p. 4) | Outline 50.00 × 69.20 × 2.39 mm; mechanical drawing and FPC tail p. 4; pin table p. 5; SPI wiring p. 6; electrical p. 7 | On sale on Newhaven's product page; not on Newhaven's discontinued-products page and in none of its 70 end-of-life notices (both read 2026-12-25) |
| 5 | NHD-2.8-240320AF-CSXP-F (DS1), Rev1A to Rev1B changes | `newhaven-NHD-2.8-240320AF-CSXP-F_TransitionGuide-2025-07-16.pdf` | reference | Product Transition Guide, July 16, 2025 | Exact part number in the title (p. 1) | Pin comparison p. 1; backlight and mode pins p. 2 | n/a |
| 6 | ST7789VI, the controller inside DS1 | `sitronix-ST7789VI-V1.6.pdf` | reference | Sitronix ST7789VI datasheet, V1.6, 2020/01 | Controller named on the panel drawing ("Driver IC ST7789VI") | n/a (chip on glass) | n/a |
| 7 | ST7789V command set, linked from the panel spec | `sitronix-ST7789V-V1.3.pdf` | reference | Sitronix ST7789V datasheet, V1.3, 2014/03 | Not the fitted controller (ST7789VI is); command reference only | n/a | n/a |
| 8 | 54132-4062 (J2) | `molex-54132-4062-SD-54132-064-revG.pdf` | accepted | Sales drawing SD-54132-064 rev G, 2018/03/14 (sheets 1–3), with taping drawing SD-54132-065 (sheets 4–5) | Exact part number in the table on p. 1 (40 circuits, embossed tape) | Right angle, bottom contact, 2.0 mm high; connector p. 1; PCB pattern p. 2; FPC it accepts p. 3 | "Active" on Molex's part page (page last published 2026-11-23) |
| 9 | 54132-4062 (J2) | `molex-54132-PS-54132-061-revD.pdf` | accepted | Product specification PS-54132-061 rev D, 2005/09/02 | p. 1: covers 54132-\*\*68 and 54132-\*\*62 (embossed tape pack of \*\*68); 54132-4062 is the 40-circuit \*\*62 | n/a | as row 8 |
| 10 | 54132 series (J2), handling | `molex-Easy-On-slider-2297470000-AS-revA.pdf` | reference | Application specification 2297470000-AS rev A, 2025/06/12 | Series document, not an ordering table | n/a | n/a |
| 11 | 54132-4062 (J2), reel packing | `molex-54132-SPK-54132-001.pdf` | reference | Packaging specification SPK-54132-001, revision G1 (PDF made 2024-04-10) | Covers 54132-\*\*62 | n/a | n/a |
| 12 | AO3400A (Q1) | `aos-AO3400A-rev3.1.pdf` | accepted | AO3400A datasheet, Rev 3.1, July 2023 | Single-part datasheet: the part number is the title (p. 1). It has no ordering table; see rows 13 and 14 | SOT23; no drawing in this file | "Full Production" on AOS's product page |
| 13 | AO3400A (Q1), package | `aos-SOT23-PO-00001-revN.pdf` | accepted | SOT23 package outline PO-00001, version N (2023-10-20) | Linked from the AO3400A product page as its package | SOT23 outline and recommended land pattern, p. 1 | n/a |
| 14 | AO3400A (Q1), marking | `aos-AO3400A-marking-PD-00659-revC.pdf` | accepted | Marking description PD-00659, version C | AO3400A and AO3400AL both listed, marking code X0 (p. 1) | SOT-23 | n/a |
| 15 | MAX98357AETE+T (U5) | `adi-MAX98357A-MAX98357B-rev16.pdf` | accepted | 19-6779, Rev 16, 2/26 | Exact part number on p. 34 (Ordering Information: −40 to +85 °C, 16 TQFN, top mark +AKK) | 16 TQFN 3 × 3 mm, package code T1633+4, outline 21-0136, land pattern 90-0031 (p. 35); drawings p. 36–37; pinout p. 15 | "Production" per a web-search reading of ADI's product page; the page itself returned HTTP 403 to scripts |
| 16 | AS06608PS-R (LS1) | `pui-AS06608PS-R-revD.pdf` | accepted | Drawing AS06608PS-R, rev D, 10/22/2020 | Exact part number in the title block (p. 1) | 66.3 mm square frame, 29 mm deep; p. 1 | Not confirmed: puiaudio.com refused every scripted request |
| 17 | B2B-XH-A(LF)(SN) (J3), XHP-2, SXH-001T-P0.6 | `jst-XH-catalog-eXH-2025-07.pdf` | accepted | XH connector catalogue `eXH.pdf` (no document number; PDF dated 2025-07-30) | B2B-XH-A on p. 5, with note 1 "This product displays (LF)(SN) on a label"; XHP-2 on p. 4; SXH-001T-P0.6 on p. 3 | 2.5 mm pitch through-hole header; PCB layout p. 2; header p. 5; housing p. 4; contact p. 3 | Listed on JST's XH series page; no status field there |
| 18 | B3W-4150 (SW1–SW16) | `aratas-omron-B3W-A075-E1-08.pdf` | accepted | Cat. No. A075-E1-08, 1122 (0207) = Nov 2022; © OMRON Corporation 2007-2022 | Exact part number on p. 1 (12 × 12 mm, projected plunger 7.3 mm, 1.96 N, with ground terminal, 100 per bag) | Through-hole, 12 × 12 mm; dimensions and PCB holes p. 5; ratings p. 2 | "In production" on the Aratas B3W page (model list) |
| 19 | B32-1310, B32-1330, B32-1350, B32-1380 (key tops for SW1–SW16) | `aratas-omron-B32-A077-E1-08.pdf` | accepted | Cat. No. A077-E1-08, 1122 (0207) = Nov 2022; © OMRON Corporation 2007-2022 | All four on p. 1 (12 × 12 mm column: black -1310, yellow -1330, green -1350, red -1380), for B3W-4000 projected-plunger models | Key top 12 × 12 mm; dimensions and panel cut-out p. 3 | Page reachable; per-model status not readable by script |
| 20 | B3W-4150 | `omron-B3W-A075-E1-07.pdf` | design-used | Cat. No. A075-E1-07, 1014(0207) = Oct 2014 | Exact part number on p. 1 | as row 18 | Superseded by row 18; the technical content is identical |
| 21 | B32-1310 / -1330 / -1350 / -1380 | `omron-B32-A077-E1-07.pdf` | design-used | Cat. No. A077-E1-07, 1218(0207) = Dec 2018 | All four on p. 1 | as row 19 | Superseded by row 19; the technical content is identical |
| 22 | B3W series (SW1–SW16), handling and soldering | `aratas-omron-tactile-switch-safety-precautions-A205-E1-07.pdf` | reference | Tactile Switch Safety Precautions, Cat. No. A205-E1-07; © OMRON Corporation 2007-2025 | Names B3W in the soldering and washing sections (p. 1–2) | n/a | n/a |
| 23 | USB4105-GF-A (J1) | `gct-USB4105-drawing-revB4.pdf` | accepted | Drawing USB4105, revision B4 (PCN), 18/12/23 | Ordering grid on p. 1: USB4105-XX-A-XXX; GF = gold flash, A = tape and reel, no last field = 0.95 mm shell stake. That gives USB4105-GF-A | USB-C 16-pin, top mount, SMT pins with through-hole shell stakes; PCB layout and pin table p. 1; packing p. 2 | "Active" per a web-search reading of GCT's listing; the product page returned HTTP 403 to scripts |
| 24 | USB4105-GF-A (J1) | `gct-USB4105-spec-revA3.pdf` | accepted | Product Specification USB4105, revision A3, 27/02/23 | Series specification (USB4105); ratings p. 2–4 | n/a | as row 23 |
| 25 | TPS259531DSGR (U2) | `ti-TPS2595-SLVSE57C.pdf` | accepted | SLVSE57C, June 2017, revised April 2018 (Rev C) | Exact part number on p. 38 (package addendum: Active, WSON DSG 8, 3000 reel, marking ES31, −40 to 125 °C); variant table p. 3 | WSON-8 2 × 2 mm, DSG0008A; outline p. 46; land pattern p. 47 | Active (p. 38) |
| 26 | TPS62162DSGR (was U3; **superseded 25 Dec 2026**, see `manifest-design-revision.md` section 4) | `superseded/ti-TPS6216x-SLVSAM2E.pdf` | accepted | SLVSAM2E, Nov 2011, revised May 2017 (Rev E) | Exact part number on p. 30 (package addendum: Active, marking QUC); 3.3 V option p. 4 | WSON-8 2 × 2 mm, DSG0008A; outline p. 36; land pattern p. 37; pinout p. 4 | Active (p. 30) |
| 27 | TLV809EA29DBZR (U4) | `ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf` | accepted | SLVSES2J, Aug 2018, revised May 2021 (Rev J) | Exact part number on p. 31 (package addendum: Active, SOT-23 DBZ 3, marking 929A); naming p. 3; "29" = 2.93 V p. 26 | SOT-23-3, DBZ0003A; outline p. 42; land pattern p. 43; pinout p. 4–5 | Active (p. 31) |
| 28 | TPD4E05U06DQAR (U6–U8) | `ti-TPDxE05U06-SLVSBO7O.pdf` | accepted | SLVSBO7O, Dec 2012, revised Aug 2024 (Rev O) | Exact part number on p. 37 (package addendum: Active, USON DQA 10) | USON-10 2.5 × 1 mm. Two outlines are in the document: DQA0010A p. 28–30 and DQA0010B p. 31–33; pinout p. 4 | Active (p. 37) |
| 29 | DFE252012F-2R2M=P2 (L1) | `murata-DFE252012F-spec-JETE243A-0017D-01.pdf` | accepted | Reference specification J(E)TE243A-0017D-01 (PDF made 2024-08-22), marked "Reference Only" | Exact part number on p. 2 (2.2 µH ±20 %, 82 mΩ max, 3.3 A, 2.3 A) | 2.5 × 2.0 × 1.2 mm; dimensions p. 1; recommended PCB pattern p. 5; cautions p. 7 | "In Production" in Murata's product record; Murata's "recommended" flag is "NO" |
| 30 | DFE252012F-2R2M=P2 (L1) | `murata-DFE252012F-catalog-2016.pdf` | design-used | Catalogue sheet, PDF made 2016-06-06 (no document number) | Exact part number listed | Land pattern on p. 1 | Older sheet the research note read; row 29 is current |

## 2. Source and checksum

| # | File | Source URL | SHA-256 | Downloaded |
|---|---|---|---|---|
| 1 | `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` | https://www.espressif.com/sites/default/files/documentation/esp32-s3-wroom-1_wroom-1u_datasheet_en.pdf | `27d71971da07c280c6068d08c74720d1a25b8f20cf8494dc1765bdd28d40d435` | 2026-12-25 |
| 2 | `espressif-ESP32-S3-v2.2.pdf` | https://www.espressif.com/sites/default/files/documentation/esp32-s3_datasheet_en.pdf | `2d5a7cb7fd559d8d972bd88db32669c0196d23f22d7afaafb0f63d099b589a3f` | 2026-12-25 |
| 3 | `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf` | https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/esp-hardware-design-guidelines-en-master-esp32s3.pdf | `92c7fe15956f7c5e3062ce0a21f31e334c6b3d9bc937557a038326a168529737` | 2026-12-25 |
| 4 | `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` | https://newhavendisplay.com/content/specs/NHD-2.8-240320AF-CSXP-F.pdf | `840cba2addea6377373253e19276e5a9f6182509bb8c01c35fe5f084bb63023c` | 2026-12-25 |
| 5 | `newhaven-NHD-2.8-240320AF-CSXP-F_TransitionGuide-2025-07-16.pdf` | https://newhavendisplay.com/content/docs/NHD-2.8-240320AF-CSXP-F_TransitionGuide.pdf | `3540fe094876efcb119f3c1c9070110813e5101c6f4239ab7f5fbc75295799f1` | 2026-12-25 |
| 6 | `sitronix-ST7789VI-V1.6.pdf` | https://support.newhavendisplay.com/hc/article_attachments/28274702816407 (attachment of Newhaven's article https://support.newhavendisplay.com/hc/en-us/articles/10814990300823-ST7789VI, which the panel's product page links) | `619426e8f173ceb5c0f121b715514e8f2a7cf6110c1126edf99e8a091d26fd02` | 2026-12-25 |
| 7 | `sitronix-ST7789V-V1.3.pdf` | https://newhavendisplay.com/content/datasheets/ST7789V.pdf (linked from the panel spec as https://www.newhavendisplay.com/appnotes/datasheets/LCDs/ST7789V.pdf) | `8ecf0e438aa25554efc473a4cfe6e436f3fb33e68cd876b25041557235d04ca1` | 2026-12-25 |
| 8 | `molex-54132-4062-SD-54132-064-revG.pdf` | https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/salesdrawingpdf/541/54132/541324062_sd.pdf | `9ef1171827956f4c50fa2710bf9c18f66cc7c0c51170092e5732fe3e5db1958c` | 2026-12-25 |
| 9 | `molex-54132-PS-54132-061-revD.pdf` | https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/productspecificationpdf/541/54132/PS-54132-061-001.pdf | `3a624c39e340bef5833e7f3718001e66dd6a1529aa90a8e6e2b1952d7d8866ea` | 2026-12-25 |
| 10 | `molex-Easy-On-slider-2297470000-AS-revA.pdf` | https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/applicationspecificationspdf/229/229747/2297470000-AS-JP.pdf | `e385d6c5f590dc90ad6abb44b10a9cbe2b6ff2fd4dec0ab19960594c1d61a3bd` | 2026-12-25 |
| 11 | `molex-54132-SPK-54132-001.pdf` | https://www.molex.com/content/dam/molex/molex-dot-com/products/automated/en-us/packagingspecificationpdf/541/54132/SPK-54132-001-001.pdf | `5cf1dcd260fb1a3d3f50b18910253c1d751621c5f55e5bb2c5da0a77237b53fb` | 2026-12-25 |
| 12 | `aos-AO3400A-rev3.1.pdf` | https://www.aosmd.com/res/datasheets/AO3400A.pdf | `9c60d0b6c1ddc7609a4b788a91181468d8ffe6c3e9ba425c3d8ffc5ba88c5033` | 2026-12-25 |
| 13 | `aos-SOT23-PO-00001-revN.pdf` | https://www.aosmd.com/sites/default/files/res/package/SOT23.pdf | `b6fac64d55f133ce74dd85ddddc618c3d5408e9531cb21e660f6a8ef3d8c5408` | 2026-12-25 |
| 14 | `aos-AO3400A-marking-PD-00659-revC.pdf` | https://www.aosmd.com/sites/default/files/res/markings/AO3400A.pdf | `1509889690255bbb7e1a88d3aeb722672bd5f9b4d9194688f0e55283e633fa19` | 2026-12-25 |
| 15 | `adi-MAX98357A-MAX98357B-rev16.pdf` | https://www.analog.com/media/en/technical-documentation/data-sheets/max98357a-max98357b.pdf | `dea228ad619901d34c2f5f106243bdb9b9e95e38989d4d66fd6c6c489bfa6f1c` | 2026-12-25 |
| 16 | `pui-AS06608PS-R-revD.pdf` | https://api.puiaudio.com/filename/AS06608PS-R.pdf (PUI's own file host; the page URL https://puiaudio.com/file/specs-AS06608PS-R.pdf resets every scripted connection) | `0c8051e411d352137f5583e0ccbb64ad445dc108ba7133f4c7eed5015f0e1e64` | 2026-12-25 |
| 17 | `jst-XH-catalog-eXH-2025-07.pdf` | https://www.jst-mfg.com/product/pdf/eng/eXH.pdf (the "Catalog" link on https://www.jst-mfg.com/product/index.php?series=277) | `9426b136902f11900825077535e5c65032b7fbc31ffb59c5e9e1f463bb20fb90` | 2026-12-25 |
| 18 | `aratas-omron-B3W-A075-E1-08.pdf` | https://www.aratas.com/us-en/datasheet_pdf/A075-E1.pdf (same bytes at https://components.omron.com/us-en/datasheet_pdf/A075-E1.pdf) | `027b40fb8458e42caa51a10c5b6a89881c4bc946e6d523b0ff462ab8640a11b3` | 2026-12-25 |
| 19 | `aratas-omron-B32-A077-E1-08.pdf` | https://www.aratas.com/us-en/datasheet_pdf/A077-E1.pdf (same bytes at https://components.omron.com/us-en/datasheet_pdf/A077-E1.pdf) | `087f7a86f21973a0bff0c48bc8ef80344cc3061df03c94a0713f96229c491a80` | 2026-12-25 |
| 20 | `omron-B3W-A075-E1-07.pdf` | https://omronfs.omron.com/en_US/ecb/products/pdf/en-b3w.pdf | `55fffc71edf3abff8fda2086f2490e375bb8a6594e8fed588bb6e5c67b9f9dc3` | 2026-12-25 |
| 21 | `omron-B32-A077-E1-07.pdf` | https://omronfs.omron.com/en_US/ecb/products/pdf/en-b32.pdf | `90834f79bcb19ed59fc242f0a005d8ca47fcdbf2f4583bc53695695bb675d28f` | 2026-12-25 |
| 22 | `aratas-omron-tactile-switch-safety-precautions-A205-E1-07.pdf` | https://www.aratas.com/us-en/system/files/ds_related_pdf/A205-E1.pdf (linked from the B3W page as "Tactile Switch Safety Precautions") | `52d5ce79e459d1694c9a07c6d7e662009112b4185500567ff651974d1b775308` | 2026-12-25 |
| 23 | `gct-USB4105-drawing-revB4.pdf` | https://gct.co/files/drawings/usb4105.pdf | `fb331fbabee8392ed2937ed757c1610cb0f174b84625147c0b580a18eea8c0e5` | 2026-12-25 |
| 24 | `gct-USB4105-spec-revA3.pdf` | https://gct.co/files/specs/usb4105-spec.pdf | `372fe1bc0e0b1b4ce7e18b61514e967c7c2f883f0c7fe1f4586b567785ee9cd2` | 2026-12-25 |
| 25 | `ti-TPS2595-SLVSE57C.pdf` | https://www.ti.com/lit/ds/symlink/tps2595.pdf | `8232a038691081217286009bd81218f2c05d53348ed2d96e4a031381fc889b4f` | 2026-12-25 |
| 26 | `superseded/ti-TPS6216x-SLVSAM2E.pdf` | https://www.ti.com/lit/ds/symlink/tps62162.pdf | `35d0028a5860bb3f513ba3cf4c14c5eea490dc344239dda77a046d2cd78d9f0f` | 2026-12-25 |
| 27 | `ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf` | https://www.ti.com/lit/ds/symlink/tlv803e.pdf (`tlv809e.pdf` returns the same file) | `63952e401ebc990645372b4c55ca3a5235da84aa004d68fd91d1d9c42bf96a18` | 2026-12-25 |
| 28 | `ti-TPDxE05U06-SLVSBO7O.pdf` | https://www.ti.com/lit/ds/symlink/tpd4e05u06.pdf | `798ab5d3cf58d18abb1de446de304b402e794f10dbdba0d04bc40ea256002df8` | 2026-12-25 |
| 29 | `murata-DFE252012F-spec-JETE243A-0017D-01.pdf` | https://pim.murata.com/asset/pim4/inductor/J(E)TE243A-0017_PDF_INDUCTOR?lastModifiedDatetime=20250708072024 (the "Detailed Specifications Sheet" in Murata's product record for DFE252012F-2R2M#) | `3765c42afd2f36eae8d7b14ba8272dd4a287a937ab7b6e2e8daa0ed75df780cc` | 2026-12-25 |
| 30 | `murata-DFE252012F-catalog-2016.pdf` | https://www.murata.com/~/media/webrenewal/products/inductor/chip/tokoproducts/wirewoundmetalalloychiptype/m_dfe252012f.ashx | `6175add0e7dc8af340ee6cb7e0e6740226cc12a5de93c05f8ba1015b0503251f` | 2026-12-25 |

TI regenerates its PDFs when the package pages at the back change, so a later download of the same revision letter can
have a different checksum. The revision letter is what identifies the document.

## 3. Not obtained, and limits of each check

| Item | What is missing | Routes tried and results |
|---|---|---|
| JST per-part drawings for B2B-XH-A, XHP-2 and SXH-001T-P0.6 | The individual 2D drawing PDFs. The catalogue in row 17 covers all three parts, with dimensions, so the parts are documented. | `https://www.jst-mfg.com/product/index.php?type=10&series=277&doc=4&filename=B2B-XH-A.pdf` (same pattern for the other two): first HTTP 429, then HTTP 200 with a licence page that asks for company, department, name, address, phone and e-mail before download. Not filled in: no forms and no accepted terms under this job's rules. Browser route not tried. |
| Sitronix's own copy of the ST7789VI datasheet | Rows 6 and 7 are Sitronix documents hosted by Newhaven, the panel maker. They are reference only. | `https://www.sitronix.com.tw/` HTTP 200 with no datasheet links; a product-list URL HTTP 404; site search timed out. Sitronix does not appear to publish this datasheet openly. Browser route not tried. |
| ADI product page (status and latest revision of MAX98357A) | Row 15 was downloaded from ADI's own datasheet URL today, so it is the revision ADI serves. The status word comes from a search result, not from the page. | `https://www.analog.com/en/products/max98357a.html`: HTTP 403 with browser-style headers; an earlier fetch timed out. Manufacturer site refused scripted download; browser route not tried. |
| PUI product page (status and latest revision of AS06608PS-R) | Whether rev D is still the newest drawing, and the part's status. | `https://puiaudio.com/file/specs-AS06608PS-R.pdf`, `https://puiaudio.com/products/as06608ps-r/`, `https://www.puiaudio.com/products/as06608ps-r`: connection reset on HTTP/2 (curl error 92) and on HTTP/1.1 (TLS unexpected EOF). `https://api.puiaudio.com/product/AS06608PS-R`: HTTP 401. Manufacturer site refused scripted download; browser route not tried. |
| GCT product page (status and latest revision of USB4105) | Whether drawing B4 and specification A3 are still the newest. | `https://gct.co/connector/usb4105`: HTTP 403 by two routes. The drawing and specification URLs themselves returned HTTP 200. Manufacturer site refused scripted download; browser route not tried. |
| Aratas status for the four B32 key tops | The B32 page loads, but its model list is not in the page text a script receives. | `https://www.aratas.com/us-en/products/switches/B32`: HTTP 200. Browser route not tried. |

## 4. Where two files cover one part: which one the design uses

The rule is: keep the latest revision, and if the design was checked against an older one, keep both and say which was used.

| Part | Use this file | Also kept | Why both are kept |
|---|---|---|---|
| B3W-4150 | Row 18, `aratas-omron-B3W-A075-E1-08.pdf` (Cat. No. A075-E1-08, Nov 2022). It is the edition the maker serves today. Cite this one from now on. | Row 20, `omron-B3W-A075-E1-07.pdf` (A075-E1-07, Oct 2014) | The research note took its B3W ratings from the E1-07 edition (its link is the `omronfs.omron.com` copy). A text comparison of the two editions shows the model list, ratings, dimensions and PCB holes are the same; only the RoHS line on p. 1 and the company footer on p. 6 differ. So every B3W figure in the research note holds in E1-08, at the same page numbers. |
| B32-1310 / -1330 / -1350 / -1380 | Row 19, `aratas-omron-B32-A077-E1-08.pdf` (A077-E1-08, Nov 2022). Cite this one from now on. | Row 21, `omron-B32-A077-E1-07.pdf` (A077-E1-07, Dec 2018) | Same reason: the research note linked the E1-07 edition. Only the RoHS line on p. 1 and the footer on p. 3 differ. |
| DFE252012F-2R2M=P2 | Row 29, `murata-DFE252012F-spec-JETE243A-0017D-01.pdf`. It is Murata's current specification for this exact part number and has the PCB pattern and the mounting cautions. Cite this one from now on. | Row 30, `murata-DFE252012F-catalog-2016.pdf` | The research note took its inductor ratings from the 2016 catalogue sheet. The limits it relied on are the same in both: 2.2 µH ±20 %, 82 mΩ max, 3.3 A, 2.3 A, −40 to +125 °C. The 2016 sheet also gives typical values in brackets (68 mΩ, 3.6 A, 2.7 A) that the current specification does not repeat. The current specification adds a rule the 2016 sheet does not have (p. 7): the core has low insulation resistance, so no through holes and no copper pattern under the coil except the pads, and no other part may touch it. |
| Panel controller (inside DS1) | Row 6, `sitronix-ST7789VI-V1.6.pdf`. The panel drawing and Newhaven's product page name ST7789VI as the fitted driver. Use this one for controller limits and commands. | Row 7, `sitronix-ST7789V-V1.3.pdf` | These are two different chips' datasheets, not two revisions. Row 7 is kept only because the panel specification's own "Table of Commands" link points to it. Where the two differ, row 6 is right for this panel. Both are reference only: the panel's limits come from row 4. |

Other parts with more than one file (Molex J2, AOS Q1, GCT J1, Newhaven DS1, the Espressif module) have one file per document
type (drawing, specification, package outline, marking); these are not alternatives, and all of them apply.

## 5. Notes for whoever uses these files

- **Omron and Aratas are the same maker for these parts.** Aratas Corporation is the former OMRON electronic-components
  business. Its site (`aratas.com`, earlier `components.omron.com`) calls itself "ARATAS, formerly Omron Components".
  The documents it serves today still carry the OMRON name and catalogue numbers. Rows 18 and 19 are the current editions;
  rows 20 and 21 are the older editions the research note linked. Only the footer differs between them.
- **Pages cited in `docs/research/hardware-components.md` that have moved:**
  - Newhaven: the note cites Rev 10 (03/11/2026). Rev 11 (11/23/2026) added SPI wiring diagrams and updated the quality
    page. The note's page numbers (p. 3 drawing, p. 4 pin table, p. 6 electrical) are the numbers printed on the pages and
    still fit Rev 11; the PDF page is the printed page plus 1, which is what section 1 uses. The Rev 11 pin table says
    LED-A is "160mA @ 3.1V", not the 100 mA the note quotes.
  - MAX98357A: the note read Rev 7 from a shop's copy. In Rev 16 the EMI figure the note calls Figure 14 is Figure 15 (p. 28).
  - Espressif guidelines: the note cites the 2026-09-29 build. In the 2026-12-14 build the PDF page is the printed page plus 3.
  - Murata: the note read the 2016 sheet (row 30). The current specification is row 29.
- **Rows marked reference** are not proof of an orderable part. Do not cite them for a rating of the fitted part where
  the part's own row covers it.
- **Before the schematic starts**, the generic passives and the LED still need rows here, and the open items in section 3
  need a decision.
