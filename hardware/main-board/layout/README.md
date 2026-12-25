# Main board layout

State: parts placed, nothing routed. The board is built by script from the schematic's netlist and one placement table.
After a change in the schematic, run the scripts again.

**Units and origin, for every file here:** millimetres. Origin in the upper left corner of the board, x to the right,
y down, seen from the front (the side with the keys and the display). Parts on the back use the same coordinates.
In the KiCad file this corner lies at (60, 45) on the page. Rotation in degrees, counter-clockwise, as KiCad shows it.

| File | What it is |
|---|---|
| `floorplan.md` | Where each block is and why, the height stack, what the case must respect |
| `fabrication.md` | Limits of the board maker, our rules, layer stack, notes for the order |
| `placement.csv` | The placement table: part, x, y, rotation, side (F or B), block, reason. Edit parts only here |
| `tools/lay_data.py` | Outline, holes, posts, heights and rules, each with its source |
| `tools/run-all.sh` | Builds, checks, proves the check, draws. About two minutes. Set `TMPDIR` when `/tmp` is small |
| `kicad/` | The board, written by `tools/lay_build.py`. Do not edit by hand before the routing starts |
| `output/check-results.md` | Every measured rule with its limit |
| `output/planted-faults.md` | Faults put in on purpose, all of them found |
| `output/mechanics.json` | Outline, holes, keys, display, socket, antenna zone and speaker for the case |
| `drawings/` | Floor plan as PDF (A3, 1:1), SVG and PNG; pictures of both sides |

`tools/lay_check.py` ends with an error code when any rule is broken.
