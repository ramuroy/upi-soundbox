# Order notes, soundbox-main

Written by `tools/lay_fab.py`. The reasons are in `layout/fabrication.md`.

| Item | Value |
|---|---|
| Board | 90 x 178 mm, 4 layers, cut-out 35 x 6 mm in the upper right corner, milled |
| Material | FR-4, flammability class UL 94 V-0. **Send the certificate with the boards** |
| Thickness | 1.55 mm finished (1.6 class) |
| Finish | ENIG, lead-free, RoHS |
| Solder mask, print | Green, white. Mask covers all vias on both sides |
| Smallest track and gap | 0.16 mm (USB pair only), else 0.20; gap 0.20 mm |
| Vias | 0.30 mm finished hole, 0.70 mm pad |
| Impedance | D+ and D- on layer 1, 0.16 mm tracks, 0.20 mm gap, 90 ohm ±10 %, reference layer 2 |
| Electrical test | Every net, against the netlist in the Gerber files |

## Layers

| File | Layer | Copper or material, mm |
|---|---|---|
| layer-1-front-copper.gbr | F.Cu | 0.035 |
|  | prepreg | 0.105 |
| layer-2-ground.gbr | In1.Cu | 0.035 |
|  | core | 1.2 |
| layer-3-supplies.gbr | In2.Cu | 0.035 |
|  | prepreg | 0.105 |
| layer-4-back-copper.gbr | B.Cu | 0.035 |

## Holes

| Finished size, mm | Plated | Count | Tolerance |
|---|---|---|---|
| 0.3 | yes | 554 | ±0.10 |
| 0.6 slot | yes | 4 | ±0.10 |
| 0.65 | no | 2 | ±0.10 |
| 1 | yes | 2 | ±0.05 (J3) |
| 1.2 | yes | 80 | ±0.05 (keys) |
| 1.8 | no | 32 | ±0.05 (keys) |
| 3.2 | no | 6 | ±0.10 |

## Assembly

1. One reflow, front side only, lead-free, peak 240 to 245 °C, never over 250 °C. The module sees one reflow only. No water wash.
2. By hand afterwards: SW1 to SW16 on the front, J3 on the back. No flux inside the switches.
3. U1: do not change the module, its shield or its antenna. The antenna stands over the upper board edge.
4. Panel with borders on both long sides, separated by milling. No tab beside J1, U1 or a 1206 or 1210 capacitor.
5. The round pads on the back are test pads. No part goes there.

## Questions to answer before the order

1. Hole tolerance ±0.05 mm for the key holes and J3.
2. 0.19 mm from the two bare 0.65 mm pegs of J1 to its outer pads, as in the maker's land pattern.
3. Do you assemble VQFN-HR 2 x 2 mm, USON 1 x 2.5 mm and TQFN 3 x 3 mm, all 0.5 mm pitch, on a 90 x 178 mm board, with X-ray?
   The pages give 250 x 250 mm and 150 x 150 mm as the largest size, and 0.5 mm and 0.65 mm as the smallest QFN pitch.
4. V-0 certificate of the laminate, and its UL file number.
5. For five boards: do you source the resistors and capacitors, or accept strips shorter than 12 inches?
