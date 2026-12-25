#!/bin/sh
# Builds the board from the schematic's netlist and placement.csv, checks it, proves the check, and draws it.
# Stops at the first failure. About two minutes. Needs KiCad 10 (kicad-cli and its Python module) and matplotlib.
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
python3 tools/lay_faults.py        # plants faults in temporary copies; writes output/planted-faults.md
python3 tools/lay_draw.py          # writes drawings/floorplan.*
for side in front back; do
    [ $side = front ] && s=top || s=bottom
    kicad-cli pcb render --side $s -w 1800 --height 3300 --quality basic --background opaque -o drawings/board-$side.png "$board" > /dev/null
done
echo "all passed"
