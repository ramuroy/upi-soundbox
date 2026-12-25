#!/usr/bin/env python3
"""Writes the KiCad project from the generators.

    python3 tools/sb_build.py [target folder]        default: ../kicad

Same input, same output, byte for byte. Nothing in the target folder is edited by hand.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sb_sch_lib import PROJECT_NAME, Sheet, det_uuid, esc, mm, upgrade, write_lib_tables, write_symbol_lib  # noqa: E402
from sb_sheets import BUILDERS, SHEETS  # noqa: E402
from sb_symbols import all_symbols  # noqa: E402

HERE = Path(__file__).resolve().parent.parent
KICAD = HERE / "kicad"
ROOT_UUID = det_uuid("page/root")

# Every ERC rule of KiCad 10 is on except the simulation-model one (there is no simulation). KiCad itself leaves
# "global label appears once", "four connection points" and "footprint filters" off; here they count.
ERC_RULES = {
    "bus_definition_conflict": "error", "bus_entry_needed": "error", "bus_to_bus_conflict": "error", "bus_to_net_conflict": "error",
    "different_unit_footprint": "error", "different_unit_net": "error", "duplicate_reference": "error", "duplicate_sheet_names": "error",
    "endpoint_off_grid": "warning", "extra_units": "error", "footprint_filter": "warning", "footprint_link_issues": "warning",
    "four_way_junction": "warning", "global_label_dangling": "warning", "ground_pin_not_ground": "warning", "hier_label_mismatch": "error",
    "isolated_pin_label": "warning", "label_dangling": "error", "label_multiple_wires": "warning", "lib_symbol_issues": "warning",
    "lib_symbol_mismatch": "warning", "missing_bidi_pin": "warning", "missing_input_pin": "warning", "missing_power_pin": "error",
    "missing_unit": "warning", "multiple_net_names": "warning", "net_not_bus_member": "warning", "no_connect_connected": "warning",
    "no_connect_dangling": "warning", "pin_not_connected": "error", "pin_not_driven": "error", "pin_to_pin": "warning",
    "power_pin_not_driven": "error", "same_local_global_label": "warning", "similar_label_and_power": "warning",
    "similar_labels": "warning", "similar_power": "warning", "simulation_model_issue": "ignore", "single_global_label": "warning",
    "stacked_pin_name": "warning", "unannotated": "error", "unconnected_wire_endpoint": "warning", "undefined_netclass": "error",
    "unit_value_mismatch": "error", "unresolved_variable": "error", "wire_dangling": "error"}

# Block diagram on the first page: sheet key -> x, y (u), short text
ROOT = {
    "power-input": (20, 40, "USB-C, damping, eFuse, ESD,\\nsource current sense"),
    "buck-reset": (112, 40, "Buck converter, reset supervisor,\\npower light"),
    "module": (112, 90, "ESP32-S3-WROOM-1-N16,\\nfixture row, boot strap"),
    "display": (222, 40, "Panel connector, SPI,\\nbacklight switch"),
    "audio": (222, 90, "I2S class D amplifier,\\nspeaker plug"),
    "keypad": (222, 140, "4 x 4 key matrix,\\nESD protection"),
}
BW, BH = 70, 24


def root_text() -> str:
    out = []

    def text(t: str, x: float, y: float, size: float = 1.5, bold: bool = False) -> None:
        out.append(f'\t(text "{t}"\n\t\t(exclude_from_sim no)\n\t\t(at {mm(x)} {mm(y)} 0)\n\t\t(effects (font (size {size} {size})'
                   f'{" (thickness 0.3) (bold yes)" if bold else ""}) (justify left top))\n\t\t(uuid "{det_uuid(f"root/text/{x}/{y}")}")\n\t)\n')

    def arrow(label: str, tx: float, ty: float, *pts: tuple[float, float]) -> None:
        (x1, y1), (x2, y2) = pts[-2:]
        dx, dy = (x2 > x1) - (x2 < x1), (y2 > y1) - (y2 < y1)
        head = [(x2 - 2 * dx - dy, y2 - 2 * dy - dx), (x2, y2), (x2 - 2 * dx + dy, y2 - 2 * dy + dx)]
        for k, line in enumerate((pts, head)):
            xy = " ".join(f"(xy {mm(x)} {mm(y)})" for x, y in line)
            out.append(f"\t(polyline\n\t\t(pts {xy})\n\t\t(stroke (width 0.3) (type solid))\n"
                       f'\t\t(uuid "{det_uuid(f"root/arrow/{pts}/{k}")}")\n\t)\n')
        text(label, tx, ty, 1.4)

    text("UPI soundbox, main board", 20, 16, 4, True)
    text("Arrows show the direction of power and signals. Nets join the sheets by name (global labels). The design record is hardware/main-board/design/.", 20, 26, 1.6)
    for i, (key, title) in enumerate(SHEETS):
        x, y, desc = ROOT[key]
        out.append(
            f"\t(sheet\n\t\t(at {mm(x)} {mm(y)})\n\t\t(size {mm(BW)} {mm(BH)})\n\t\t(exclude_from_sim no)\n\t\t(in_bom yes)\n\t\t(on_board yes)\n\t\t(dnp no)\n"
            "\t\t(stroke (width 0.25) (type solid))\n\t\t(fill (color 245 245 235 1.0))\n"
            f'\t\t(uuid "{det_uuid(f"sheet/{key}")}")\n'
            f'\t\t(property "Sheetname" "{key}"\n\t\t\t(at {mm(x)} {mm(y - 0.6)} 0)\n\t\t\t(effects (font (size 1.8 1.8) bold) (justify left bottom))\n\t\t)\n'
            f'\t\t(property "Sheetfile" "{key}.kicad_sch"\n\t\t\t(at {mm(x)} {mm(y + BH + 0.6)} 0)\n\t\t\t(effects (font (size 1.1 1.1)) (justify left top))\n\t\t)\n'
            f'\t\t(instances\n\t\t\t(project "{PROJECT_NAME}"\n\t\t\t\t(path "/{ROOT_UUID}"\n\t\t\t\t\t(page "{i + 2}")\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n')
        text(f"Page {i + 2}: {title}", x + 2, y + 3, 1.8, True)
        text(desc, x + 2, y + 10, 1.5)
    arrow("5V0", 98, 47, (90, 50), (112, 50))
    arrow("USB_DP, USB_DN\\nCC1_SENSE, CC2_SENSE", 58, 95, (55, 64), (55, 102), (112, 102))
    arrow("3V3\\nCHIP_PU", 149, 72, (147, 64), (147, 90))
    arrow("5V0, 3V3", 193, 47, (182, 50), (222, 50))
    arrow("SPI, LCD_RES,\\nBL_PWM", 186, 74, (182, 96), (206, 96), (206, 58), (222, 58))
    arrow("I2S, AMP_SD", 190, 102.5, (182, 106), (222, 106))
    arrow("KEY_ROW0 to 3, KEY_COL0 to 3", 170, 153, (147, 114), (147, 152), (222, 152))
    text("Off the board: DS1 (panel, page 5), LS1 (speaker, page 6), key tops.\\n"
         "40 test pads, all on one side of the board, are drawn on the page of their net.\\n\\n"
         "Status: draft for review. Not released for layout. Written by hardware/main-board/schematic/tools/, checked by sb_check.py.", 20, 176, 1.6)
    comments = "".join(f'\t\t(comment {k + 1} "{esc(c)}")\n' for k, c in enumerate(
        ["Design record: hardware/main-board/design/architecture.md and parts.md"]))
    return ('(kicad_sch\n\t(version 20250114)\n\t(generator "eeschema")\n\t(generator_version "9.0")\n'
            f'\t(uuid "{ROOT_UUID}")\n\t(paper "A3")\n\t(title_block\n\t\t(title "Block diagram")\n\t\t(date "2026-12-25")\n\t\t(rev "A draft")\n'
            f'\t\t(company "UPI soundbox, main board")\n{comments}\t)\n\t(lib_symbols)\n' + "".join(out)
            + '\t(sheet_instances\n\t\t(path "/"\n\t\t\t(page "1")\n\t\t)\n\t)\n)\n')


def build(target: Path = KICAD, builders: dict | None = None) -> Path:
    target.mkdir(parents=True, exist_ok=True)
    symbols = all_symbols()
    write_symbol_lib(target / "soundbox.kicad_sym", symbols)
    write_lib_tables(target)
    for i, (key, title) in enumerate(SHEETS):
        s = Sheet(key, title, i + 2, ROOT_UUID, symbols, ["Design record: hardware/main-board/design/architecture.md and parts.md"])
        (builders or BUILDERS)[key](s)
        (target / f"{key}.kicad_sch").write_text(s.render(), encoding="utf-8")
    root = target / f"{PROJECT_NAME}.kicad_sch"
    root.write_text(root_text(), encoding="utf-8")
    project = {"meta": {"filename": f"{PROJECT_NAME}.kicad_pro", "version": 3},
               "erc": {"erc_exclusions": [], "meta": {"version": 0}, "rule_severities": ERC_RULES},
               "schematic": {"drawing": {"intersheets_ref_show": False}, "meta": {"version": 1}, "legacy_lib_dir": "", "legacy_lib_list": []},
               "sheets": [[ROOT_UUID, "Root"]] + [[det_uuid(f"sheet/{k}"), k] for k, _ in SHEETS], "text_variables": {}}
    (target / f"{PROJECT_NAME}.kicad_pro").write_text(json.dumps(project, indent=2) + "\n", encoding="utf-8")
    for p in [root, *(target / f"{k}.kicad_sch" for k, _ in SHEETS)]:
        upgrade(p)
    return root


if __name__ == "__main__":
    print(build(Path(sys.argv[1]) if len(sys.argv) > 1 else KICAD).name, "written")
