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
| USB pair, track and gap | 0.09 [R] | 0.13 and 0.12, from the 90 Ω build-up [I] |
| Via | tool 0.20, pad 0.40 outer, 0.45 inner [R] | finished hole 0.30, pad 0.70 |
| Copper ring, outer and inner | 0.10 and 0.125 [R] | 0.20 on vias, measured on the finished hole; 0.15 on the 0.60 mm vias under the module |
| Hole to copper | 0.20, given for inner layers [R] | 0.30; 0.19 at the two pegs of J1, as in the maker's land pattern |
| Hole to hole | 0.15 [R] | 0.30 |
| Copper to board edge | 0.20 outer, 0.25 inner [R] | 0.50 |
| Printed text, height and line | 1.0 and 0.10 [R] | 1.0 and 0.15 |
| Part to board edge | 3.0 [A] | 3.0, except J1 and the module, which belong to the edge |

Two places are close to a published limit. Ask the maker to confirm both:

- J1's pegs: 0.19 mm from a bare hole to the outer pads of the same connector.
- Vias under the module: a 0.60 mm pad with a 0.4 mm tool leaves a 0.10 mm ring. They lie in ground areas on layers 1 and 2, so
  a thin ring there does no harm. 0.70 mm pads in the module footprint would remove the question.

## Layer stack, 1.55 mm

| Layer | Use | Thickness |
|---|---|---|
| 1 | Parts, USB pair, short power surfaces | 0.035 |
| prepreg | | 0.105 |
| 2 | Solid ground | 0.035 |
| core | | 1.20 |
| 3 | 5V0, 3V3, ground | 0.035 |
| prepreg | | 0.105 |
| 4 | Signals, test pads | 0.035 |

This is the maker's 4-layer build-up for 1.6 mm boards [I]. It gives 90 Ω for 0.13/0.12 mm on the outer layers. Order it with this
build-up fixed.

## For the order

1. Finish: ENIG. The 0.5 mm pitch parts and the test pads need flat pads.
2. J3: finished hole 1.0 mm after plating (JST asks for 1.0 ±0.05).
3. Keys: finished holes 1.2 ±0.05 plated and 1.8 ±0.05 bare (Omron). The published tolerance is ±0.10 [R]. Ask for ±0.05.
4. Module: the ground pad's solder mask opens in nine 0.9 mm windows only. The vias between them, 0.3 mm, are covered by mask.
5. Panel: the module reaches 0.25 mm over the edge and the outline has a cut-out, so the board needs a panel with borders on both
   long sides [G]. Separate it by milling, not by breaking or V-cut. No tab beside J1, the module or a 1206 or 1210
   capacitor.
6. Reflow on the front only. Keys and J3 are soldered afterwards. J3 sits on the back.
7. Ask before the order: assembly size for 0.5 mm pitch, 250 x 250 mm [A] or 150 x 150 mm [G]. The board is 90 x 178 mm.
