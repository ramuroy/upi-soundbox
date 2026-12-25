#!/bin/sh
# Builds the board from the schematic's netlist, placement.csv and copper/, checks it, writes the files for the board maker, reads them back,
# proves the checks with planted faults, and draws everything. Stops at the first failure. About nine minutes.
# Needs KiCad 10 (kicad-cli and its Python module), numpy, shapely, matplotlib, Pillow and gerbv.
# After a change of the copper run tools/lay_stitch.py first, look at the board, then tools/lay_copper.py accept.
set -eu
cd "$(dirname "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
board=kicad/soundbox-main.kicad_pcb
python3 tools/lay_build.py
first=$(sha256sum "$board")
python3 tools/lay_build.py > /dev/null
[ "$first" = "$(sha256sum "$board")" ] || { echo "two builds of the board differ"; exit 1; }
python3 tools/lay_check.py         # writes output/check-results.md
python3 tools/lay_mechanics.py     # writes output/mechanics.json for the case
python3 tools/lay_fab.py           # writes output/fab/ and output/fab-read-back.md
python3 tools/lay_draw.py          # writes drawings/floorplan.* and drawings/layer-*.png
for side in front back; do
    [ $side = front ] && s=top || s=bottom
    kicad-cli pcb render --side $s -w 1800 --height 3300 --quality basic --background opaque -o drawings/board-$side.png "$board" > /dev/null
done
rm -f kicad/soundbox-main.kicad_prl
python3 tools/lay_faults.py        # plants faults in temporary copies; writes output/planted-faults.md
echo "all passed"
