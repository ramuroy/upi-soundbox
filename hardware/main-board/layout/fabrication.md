# Fabrication notes

Maker: PCB Power. Its public pages, read on 25 December 2026:

- [R] pcbpower.com/technology/technical-capabilities-rigid-pcb
- [A] pcbpower.com/technology/technical-capabilities-pcba
- [G] pcbpower.com/design-guideline-pcba
- [I] pcbpower.com/impedance-controlled-standard-build-ups

## Limits and our rules, in mm

| What | Published limit | Our rule |
|---|---|---|
| Track and gap, outer layers | 0.09 [R] | 0.20 |
| Track and gap, inner layers | 0.125 [R] | 0.20 |
| USB pair, track and gap | 0.09 [R] | 0.16 and 0.20 |
| Via | tool 0.20, pad 0.40 outer, 0.45 inner [R] | finished hole 0.30, pad 0.70 |
| Copper ring, outer and inner | 0.10 and 0.125 [R] | 0.20 on every via, measured on the finished hole |
| Hole to copper | 0.20, given for inner layers [R] | 0.30; 0.19 at the two pegs of J1, as in the maker's land pattern |
| Hole to hole | 0.15 [R] | 0.30 |
| Copper to board edge | 0.20 outer, 0.25 inner [R] | 0.50 |
| Printed text, height and line | 1.0 and 0.10 [R] | 1.0 and 0.15 |
| Part to board edge | 3.0 [A] | 3.0, except J1 and the module, which belong to the edge |

One place is close to a published limit. Ask the maker to confirm it: J1's pegs, 0.19 mm from a bare hole to the outer pads
of the same connector.

## Layer stack, 1.55 mm

| Layer | Use | Thickness |
|---|---|---|
| 1 | Parts, USB pair, short power surfaces | 0.035 |
| prepreg | | 0.105 |
| 2 | Solid ground | 0.035 |
| core | | 1.20 |
| 3 | VBUS, 5V0, 3V3, ground | 0.035 |
| prepreg | | 0.105 |
| 4 | Signals, test pads | 0.035 |

This is the maker's 4-layer build-up for 1.6 mm boards [I]. Order it with this build-up fixed.

**USB pair.** The maker's table gives 90 Ω for 0.13 mm tracks with a 0.12 mm gap. We use 0.16 mm with 0.20 mm, because a wider gap
and track are easier to make and to repair. The IPC-2141 formula gives 90.6 Ω for ours and 92.2 Ω for the maker's pair, so both are the
same within what the formula can tell. The board runs USB at full speed only (12 Mbit/s), where this is not critical.

## For the order

`tools/lay_fab.py` writes everything the maker needs to `output/fab/` (also as one zip) and reads it back:
`output/fab-read-back.md`. `output/fab/order-notes.md` is the sheet for the maker. The points behind it:

1. **Material: FR-4 with flammability class UL 94 V-0. Ask for the certificate and keep it.** The copper before the eFuse sees all that
   the charger can give, and the test lab will ask (`docs/research/india-compliance.md`, section 2).
2. Finish: ENIG. The 0.5 mm pitch parts and the test pads need flat pads.
3. J3: finished hole 1.0 mm after plating (JST asks for 1.0 ±0.05).
4. Keys: finished holes 1.2 ±0.05 plated and 1.8 ±0.05 bare (Omron). The published tolerance is ±0.10 [R]. Ask for ±0.05.
5. Module: the ground pad's solder mask opens in nine 0.9 mm windows only. The vias between them, 0.3 mm, are covered by mask.
6. Panel: the module reaches 0.25 mm over the edge and the outline has a cut-out, so the board needs a panel with borders on both
   long sides [G]. Separate it by milling, not by breaking or V-cut. No tab beside J1, the module or a 1206 or 1210
   capacitor.
7. Reflow on the front only. Keys and J3 are soldered afterwards. J3 sits on the back.
8. The module stays as sold: same antenna, same shield, no wire on it. Its approval in India holds only then.
9. Closest pads: 0.20 mm apart, measured on the board. The maker needs a solder dam only below 0.17 mm [A].
10. Ask before the order, in writing. The maker's pages contradict each other: 0.5 mm pitch on boards up to 250 x 250 mm [A], up to 150 x 150 mm in one table
    of [G], and 0.65 mm pitch for QFN in another table of [G]. VQFN-HR and USON are not named on any page. The question: "Do you assemble VQFN-HR 2 x 2 mm,
    USON 1 x 2.5 mm and TQFN 3 x 3 mm, all 0.5 mm pitch, on a 90 x 178 mm board, with X-ray?"

**Parts that we send ourselves** (from `../sourcing/2026-12-25/README.md`, section 5):

- Small parts come as strips in one piece, at least 12 inches long, with 15 spare parts for every 0603 or 1206 line. Another page asks for 7 %.
- QFN parts stay in their original packing. Each designator gets its own bag.
- For 5 boards this is far more than needed. Let the maker source the resistors and capacitors, or ask whether short strips are accepted.
