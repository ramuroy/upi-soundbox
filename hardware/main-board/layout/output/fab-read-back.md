# Read-back of the files for the board maker

Written by `tools/lay_fab.py`: the Gerber, drill and list files, read again and compared with the KiCad board.

**18 checks, 0 failed.**

| Check | In the files | On the board | |
| --- | --- | --- | --- |
| files, each with its own function | Copper Legend Paste Profile Soldermask | 10 functions | ok |
| unit | mm | mm | ok |
| copper layers | 4 | 4 | ok |
| outline: lower left corner | 0.000, 0.000 | 0, 0 | ok |
| outline: size | 90.000 x 178.000 | 90 x 178 | ok |
| layer-1-front-copper.gbr inside the outline | 0.50 to 89.50, 0.50 to 177.50 | 0.5 from the edge | ok |
| layer-2-ground.gbr inside the outline | 0.50 to 89.50, 0.50 to 177.50 | 0.5 from the edge | ok |
| layer-3-supplies.gbr inside the outline | 0.50 to 89.50, 0.50 to 177.50 | 0.5 from the edge | ok |
| layer-4-back-copper.gbr inside the outline | 0.50 to 89.50, 0.50 to 177.50 | 0.5 from the edge | ok |
| holes, plated | 554 x 0.3, 4 x 0.6 slot, 2 x 1, 80 x 1.2 | 640 | ok |
| holes, bare | 2 x 0.65, 32 x 1.8, 6 x 3.2 | 40 | ok |
| layer-1-front-copper.gbr: copper area in an independent viewer, mm² | 14183 | 14185 ±0.2 % | ok |
| layer-2-ground.gbr: copper area in an independent viewer, mm² | 15082 | 15086 ±0.2 % | ok |
| layer-3-supplies.gbr: copper area in an independent viewer, mm² | 14975 | 14978 ±0.2 % | ok |
| layer-4-back-copper.gbr: copper area in an independent viewer, mm² | 14128 | 14125 ±0.2 % | ok |
| parts in the placement file and in the BOM | 89 and 89 | the same parts | ok |
| quantities equal the number of references | all | all | ok |
| files that name a folder of this computer | none | none | ok |
