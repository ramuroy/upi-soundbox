#!/usr/bin/env python3
"""Reads the main board and writes board.json, the only thing the case knows about the board.

    python3 board_input.py            read the layout, write board.json
    python3 board_input.py --check    say whether board.json still matches the layout

Sources, all in ../hardware/main-board/layout/:
    output/mechanics.json           outline, screws, posts, keys, display, socket, antenna, speaker connector
    kicad/soundbox-main.kicad_pcb   place and outline of every part, power LED, programming row
    tools/lay_data.py               largest height of each footprint, with its datasheet
Nothing there is changed. Lengths in mm, origin at the upper left corner of the board, y down, seen from the front.
"""

from __future__ import annotations

import hashlib
import importlib.util
import json
import math
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LAYOUT = HERE.parent / "hardware" / "main-board" / "layout"
MECHANICS = LAYOUT / "output" / "mechanics.json"
PCB = LAYOUT / "kicad" / "soundbox-main.kicad_pcb"
DATA = LAYOUT / "tools" / "lay_data.py"
OUT = HERE / "board.json"
PROGRAMMING_ROW = ("TP3", "TP8", "TP9", "TP5", "TP11", "TP10")


def nested(text: str) -> list:
    """The KiCad file as nested lists."""
    stack: list[list] = [[]]
    for m in re.finditer(r'\(|\)|"((?:[^"\\]|\\.)*)"|[^\s()]+', text):
        tok = m.group(0)
        if tok == "(":
            stack.append([])
        elif tok == ")":
            done = stack.pop()
            stack[-1].append(done)
        else:
            stack[-1].append(m.group(1) if m.group(1) is not None else tok)
    return stack[0][0]


def subs(node: list, key: str) -> list[list]:
    return [n for n in node if isinstance(n, list) and n and n[0] == key]


def layout_data():
    """lay_data.py as a module, without leaving a compiled copy beside it."""
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location("lay_data", DATA)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["lay_data"] = mod
    spec.loader.exec_module(mod)
    return mod


def read_board() -> dict:
    data = layout_data()
    mech = json.loads(MECHANICS.read_text(encoding="utf-8"))
    root = nested(PCB.read_text(encoding="utf-8"))
    ox, oy = data.PAGE
    parts, spots = [], {}
    for fp in subs(root, "footprint"):
        name = fp[1].split(":")[-1]
        ref = next((p[2] for p in subs(fp, "property") if p[1] == "Reference"), "?")
        at = [float(v) for v in subs(fp, "at")[0][1:]]
        x, y, rot = at[0] - ox, at[1] - oy, math.radians(at[2] if len(at) > 2 else 0.0)
        spots[ref] = [round(x, 3), round(y, 3)]
        height = data.HEIGHT.get(name)
        if height is None:                       # test pads, fiducials, screw holes: no body
            continue
        pts = []
        for kind in ("fp_line", "fp_rect", "fp_arc", "fp_circle", "fp_poly"):
            for g in subs(fp, kind):
                if subs(g, "layer")[0][1] not in ("F.Fab", "B.Fab"):
                    continue
                for key in ("start", "end", "mid"):
                    pts += [(float(p[1]), float(p[2])) for p in subs(g, key)]
                for p in subs(g, "pts"):
                    pts += [(float(q[1]), float(q[2])) for q in subs(p, "xy")]
        if not pts:
            raise SystemExit(f"{ref}: no body outline in {name}")
        c, s = math.cos(rot), math.sin(rot)
        world = [(x + px * c + py * s, y - px * s + py * c) for px, py in pts]
        parts.append({"ref": ref, "side": "B" if subs(fp, "layer")[0][1] == "B.Cu" else "F", "height": height,
                      "box": [round(v, 3) for v in (min(p[0] for p in world), min(p[1] for p in world),
                                                    max(p[0] for p in world), max(p[1] for p in world))]})
    return {
        "note": "Written by board_input.py. Do not edit: change the board, then run the script again.",
        "sources": {p.relative_to(HERE.parent).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in (MECHANICS, PCB, DATA)},
        "mechanics": mech,
        "parts": sorted(parts, key=lambda p: p["ref"]),
        "power_led": spots["D1"],
        "programming_row": [spots[r] for r in PROGRAMMING_ROW],
    }


def geometry(board: dict) -> dict:
    """The part of board.json that shapes the case."""
    return {k: v for k, v in board.items() if k not in ("note", "sources")}


def main() -> int:
    now = read_board()
    if "--check" in sys.argv:
        if not OUT.exists():
            print("board.json is missing")
            return 1
        same = geometry(json.loads(OUT.read_text(encoding="utf-8"))) == geometry(json.loads(json.dumps(now)))
        print("board.json matches the layout" if same else "THE BOARD HAS CHANGED: run board_input.py, then build and check the case again")
        return 0 if same else 1
    OUT.write_text(json.dumps(now, indent=1) + "\n", encoding="utf-8")
    print(f"board.json written: {len(now['parts'])} parts with a body")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
