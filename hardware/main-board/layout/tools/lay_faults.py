#!/usr/bin/env python3
"""Plants faults one at a time in a scratch copy and shows that lay_check.py finds each of them.

    python3 tools/lay_faults.py        writes ../output/planted-faults.md, exit code 0 only when every fault was found
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

import pcbnew

import lay_data as D
from lay_build import build, pt
from lay_check import Checker


def move(ref: str, **new):
    """Changes one row of the placement table."""
    def f(rows: dict[str, D.Place]) -> None:
        for k, v in new.items():
            setattr(rows[ref], k, v)
    return f


def swap(a: str, b: str):
    def f(rows: dict[str, D.Place]) -> None:
        p, q = rows[a], rows[b]
        (p.x, p.y), (q.x, q.y) = (q.x, q.y), (p.x, p.y)
    return f


def edit_net(ref: str, num: str, net: str):
    def f(board) -> None:
        for p in board.FindFootprintByReference(ref).Pads():
            if p.GetNumber() == num:
                p.SetNet(board.FindNet(net))
    return f


def drop(ref: str):
    def f(board) -> None:
        board.Remove(board.FindFootprintByReference(ref))
    return f


def via(x: float, y: float):
    def f(board) -> None:
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(pt(x, y))
        v.SetWidth(pcbnew.FromMM(0.7))
        v.SetDrill(pcbnew.FromMM(0.3))
        v.SetNet(board.FindNet("GND"))
        board.Add(v)
    return f


# name, kind (table or board), change, text that must be among the failed checks
FAULTS = [
    ("input capacitor C11 4 mm away from the eFuse", "table", move("C11", y=25.4, x=61.2), "C11 to pin IN"),
    ("ILM resistor and DVDT capacitor swapped", "table", swap("R3", "C12"), "R3 to pin ILM"),
    ("buck input capacitor turned round", "table", move("C2", rot=180), "C2 to pin OUT"),
    ("C3 turned round, ground far from U3", "table", move("C3", rot=270), "C3 ground"),
    ("feedback divider beside the switch node", "table", move("R13", x=59.6, y=41.6), "FB parts away from BUCK_SW"),
    ("USB socket 2 mm nearer to the module", "table", move("J1", x=50.3), "antenna to cable plug"),
    ("module turned, antenna over the board", "table", move("U1", rot=180), "antenna points to the top edge"),
    ("module 3 mm lower, antenna over the board", "table", move("U1", y=15.5), "antenna clear of the board"),
    ("J2 turned round, contacts in the wrong order", "table", move("J2", rot=180), "panel pin n over circuit 41 - n"),
    ("resistor under the display", "table", move("R9", x=48.0, y=60.0), "parts and front pads under the display"),
    ("test pad on the front under the tail", "table", move("TP7", x=28.0, y=26.0, side="F"), "parts and front pads under the tail"),
    ("speaker connector on the front, plug too high", "table", move("J3", side="F"), "highest part on the front"),
    ("reflow part on the back", "table", move("D1", side="B"), "reflow parts on the back"),
    ("two parts in one place", "table", move("C14", x=63.9, y=30.2), "courtyards do not overlap"),
    ("1210 capacitor 2 mm from the edge", "table", move("C4", y=9.8, x=57.8), "rule 14: C4 to board edge"),
    ("ESD array behind the series resistors", "table", move("U7", y=91.0), "U7 between the keys and the series resistors"),
    ("one key 0.5 mm off the grid", "table", move("SW6", x=36.5), "keys on the 18 mm grid"),
    ("U0TXD pad far from the module pin", "table", move("TP10", y=45.0), "pad U0TXD to its module pin"),
    ("two programming pads swapped", "table", swap("TP8", "TP9"), "programming row: nets"),
    ("one pad on the wrong net", "board", edit_net("R39", "2", "GND"), "net of every pad"),
    ("one part missing", "board", drop("C9"), "every netlist part once"),
    ("via under the coil of L1", "board", via(62.9, 41.1), "design rule check"),
    ("via under the display tail", "board", via(28.0, 25.0), "vias under the wide part of the tail"),
    ("via in a screw circle", "board", via(5.0, 7.8), "design rule check"),
]


def write_table(rows: dict[str, D.Place], path: Path) -> None:
    with path.open("w", encoding="utf-8") as f:
        f.write("ref,x,y,rot,side,block,why\n")
        for p in rows.values():
            f.write(f'{p.ref},{p.x},{p.y},{p.rot},{p.side},{p.block},"{p.why}"\n')


def main() -> int:
    out = ["# Planted faults", "", "Written by `tools/lay_faults.py`. Each fault was put into a scratch copy of the board, one at a time.", "",
           "| Fault | Found | Failed checks |", "| --- | --- | --- |"]
    missed = 0
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp) / "x" / "layout" / "kicad"
        base.mkdir(parents=True)
        (Path(tmp) / "x" / "schematic").symlink_to(D.SCHEMATIC, target_is_directory=True)
        table = Path(tmp) / "placement.csv"
        write_table(D.read_table(), table)
        build(base, table)
        clean = Checker(base, table)
        n = clean.run()
        out.append(f"| none | {'nothing, as it should be' if n == 0 else '**false alarm**'} | {n} |")
        missed += n > 0
        for name, kind, change, want in FAULTS:
            rows = D.read_table()
            if kind == "table":
                change(rows)
            write_table(rows, table)
            build(base, table)
            if kind == "board":
                file = base / f"{D.NAME}.kicad_pcb"
                board = pcbnew.LoadBoard(str(file))
                change(board)
                pcbnew.SaveBoard(str(file), board, True)
            c = Checker(base, table, drc=kind == "board")          # the design rule check takes most of the time
            c.run()
            bad = [r[1] for r in c.rows if not r[4]]
            hit = any(want in b for b in bad)
            missed += not hit
            print(("found   " if hit else "MISSED  ") + name + f" ({len(bad)} checks failed)" + ("" if hit else ": " + "; ".join(bad)))
            out.append(f"| {name} | {'yes' if hit else '**no**'} | {len(bad)}, first the expected one: {want} |" if hit else f"| {name} | **no** | {'; '.join(bad[:3])} |")
    out += ["", f"{len(FAULTS)} faults, {missed} missed.", ""]
    D.OUTPUT.mkdir(exist_ok=True)
    (D.OUTPUT / "planted-faults.md").write_text("\n".join(out), encoding="utf-8")
    print(f"{len(FAULTS)} faults, {missed} missed")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
