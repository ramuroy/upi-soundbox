#!/bin/sh
# Writes the schematic from the generators, checks it, and proves the checks. Stops at the first failure.
# About three minutes. Needs KiCad 10 (kicad-cli and its Python module), matplotlib, pdftotext and the datasheet PDFs.
set -eu
cd "$(dirname "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
python3 tools/sb_footprints.py > /dev/null
python3 tools/sb_build.py
python3 tools/sb_check.py          # all gates; writes output/
python3 tools/sb_connector.py      # writes drawings/
python3 tools/sb_pin_report.py     # writes the pin list of the self-review
python3 tools/sb_faults.py         # plants faults in temporary copies; writes output/planted-faults.md
python3 tools/sb_check.py --no-output > /dev/null
echo "all passed"
