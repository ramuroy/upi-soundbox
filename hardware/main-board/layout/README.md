# Main board layout

State: parts placed, every net routed, files for the board maker written. Not reviewed by a second person, not ordered.
The board is built by script from the schematic's netlist, one placement table and the copper files. After a change in the
schematic, run the scripts again. **Start with `routing.md`**: it has the state, the next steps and the tools you need.

**Units and origin, for every file here:** millimetres. Origin in the upper left corner of the board, x to the right,
y down, seen from the front (the side with the keys and the display). Parts on the back use the same coordinates.
In the KiCad file this corner lies at (60, 45) on the page. Rotation in degrees, counter-clockwise, as KiCad shows it.

| File | What it is |
|---|---|
| `floorplan.md` | Where each block is and why, the height stack, what the case must respect |
| `routing.md` | How the copper runs and why, what is open, next steps, starting on another PC |
| `fabrication.md` | Limits of the board maker, our rules, layer stack, notes for the order |
| `placement.csv` | The placement table: part, x, y, rotation, side (F or B), block, reason. Edit parts only here |
| `copper/` | The copper as text, one file per block. Edit tracks, vias and areas only here |
| `tools/lay_data.py` | Outline, holes, posts, heights and rules, each with its source |
| `tools/lay_stitch.py` | Writes the ground vias, `copper/90-stitch.txt`. Run it after a change of the copper |
| `tools/lay_copper.py` | Reads `copper/`. With `accept` it records that the copper has been looked at |
| `tools/run-all.sh` | Builds, checks, writes and reads back the files for the maker, draws, proves the check. About nine minutes. Set `TMPDIR` when `/tmp` is small |
| `kicad/` | The board, written by `tools/lay_build.py`. Do not edit it by hand: the next build writes it again |
| `output/check-results.md` | Every measured rule with its limit |
| `output/planted-faults.md` | Faults put in on purpose, all of them found |
| `output/fab/` | Files for the board maker: Gerbers, drills, assembly drawings, parts list, order notes, all in one zip |
| `output/fab-read-back.md` | The same files read again and compared with the board |
| `output/mechanics.json` | Outline, holes, keys, display, socket, antenna zone and speaker for the case |
| `drawings/` | Floor plan as PDF (A3, 1:1), SVG and PNG; pictures of both sides and of the four copper layers |

`tools/lay_check.py` ends with an error code when any rule is broken.
