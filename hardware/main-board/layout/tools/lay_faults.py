#!/usr/bin/env python3
"""Plants faults one at a time in a scratch copy and shows that lay_check.py finds each of them.

    python3 tools/lay_faults.py        writes ../output/planted-faults.md, exit code 0 only when every fault was found
"""

from __future__ import annotations

import re
import shutil
import sys
import tempfile
from pathlib import Path

import pcbnew

import lay_data as D
import lay_fab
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


def net_of(board, short: str):
    return next(n for name, n in board.GetNetsByName().items() if D.short(str(name)) == short)


def at(item) -> tuple[float, float]:
    p = item.GetPosition()
    return p.x / 1e6 - D.PAGE[0], p.y / 1e6 - D.PAGE[1]


def track(net: str, layer: int, *points: tuple[float, float], width: float = 0.2):
    def f(board) -> None:
        for a, b in zip(points, points[1:]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pt(*a))
            t.SetEnd(pt(*b))
            t.SetWidth(pcbnew.FromMM(width))
            t.SetLayer(layer)
            t.SetNet(net_of(board, net))
            board.Add(t)
    return f


def no_vias(net: str, x0: float, y0: float, x1: float, y1: float):
    """Takes away the vias of a net in a box."""
    def f(board) -> None:
        for t in [t for t in board.GetTracks() if t.GetClass() == "PCB_VIA" and D.short(t.GetNetname()) == net]:
            if x0 <= at(t)[0] <= x1 and y0 <= at(t)[1] <= y1:
                board.Remove(t)
    return f


def thin(net: str, width: float):
    def f(board) -> None:
        for t in board.GetTracks():
            if t.GetClass() == "PCB_TRACK" and D.short(t.GetNetname()) == net:
                t.SetWidth(pcbnew.FromMM(width))
    return f


def no_pour(layer: int, x0: float, y0: float, x1: float, y1: float):
    """An area without poured copper."""
    def f(board) -> None:
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowZoneFills(True)
        for k in (z.SetDoNotAllowTracks, z.SetDoNotAllowVias, z.SetDoNotAllowPads, z.SetDoNotAllowFootprints):
            k(False)
        z.SetLayer(layer)
        o = z.Outline()
        o.NewOutline()
        for p in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            o.Append(pt(*p))
        board.Add(z)
    return f


def ink(x: float, y: float):
    def f(board) -> None:
        t = pcbnew.PCB_TEXT(board)
        t.SetText("X")
        t.SetPosition(pt(x, y))
        t.SetLayer(pcbnew.F_SilkS)
        t.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(1.0), pcbnew.FromMM(1.0)))
        board.Add(t)
    return f


def cut(net: str):
    """Takes away the longest track of a net."""
    def f(board) -> None:
        board.Remove(max((t for t in board.GetTracks() if t.GetClass() == "PCB_TRACK" and D.short(t.GetNetname()) == net), key=lambda t: t.GetLength()))
    return f


def open_vias(board) -> None:
    for t in board.GetTracks():
        if t.GetClass() == "PCB_VIA":
            t.SetFrontTentingMode(pcbnew.TENTING_MODE_NOT_TENTED)


# name, kind, change, text that must be among the failed checks.
# table: a changed placement; board: a changed board, with KiCad's rule check; copper: changed copper, areas filled again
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
    ("one track missing", "board", cut("LCD_DC"), "design rule check"),
    ("ground track 0.1 mm beside LED_K1", "board", track("GND", pcbnew.F_Cu, (15.0, 3.55), (18.0, 3.55)), "design rule check"),
    ("part moved 0.3 mm after its copper was drawn", "stale", move("C14", x=64.2), "pads of every net where they were"),
    ("copper of VBUS on layer 3 pinched to about 2 mm", "copper", no_pour(pcbnew.In2_Cu, 53.0, 16.0, 55.4, 17.2), "J1 to U2: narrowest place"),
    ("copper of 5V0 to the amplifier pinched", "copper", no_pour(pcbnew.In2_Cu, 61.4, 46.0, 73.0, 48.0), "U2 to the amplifier: narrowest place"),
    ("upper vias at pin IN of U2 missing", "copper", no_vias("VBUS", 59.0, 25.0, 61.4, 28.0), "pin IN of U2, both ends: vias"),
    ("speaker track 0.3 mm wide", "copper", thin("SPK_P", 0.3), "SPK_P: track thinner"),
    ("signal track 0.15 mm wide", "copper", thin("LCD_MOSI", 0.15), "no track thinner"),
    ("signal on layer 2, across the USB pair", "copper", track("BOOT", pcbnew.In1_Cu, (40.0, 15.0), (56.0, 15.0)), "USB pair: open area in layer 2"),
    ("the plane cut under the display bus", "copper", no_pour(pcbnew.In1_Cu, 55.0, 22.5, 55.6, 26.5), "display clock: open area in layer 2"),
    ("signal on layer 3", "copper", track("BOOT", pcbnew.In2_Cu, (20.0, 90.0), (30.0, 90.0)), "layer 3 carries only supplies"),
    ("USB line with a layer change", "copper", lambda b: (via(48.12, 15.0)(b), [t.SetNet(net_of(b, "USB_DP_J1")) for t in b.GetTracks() if t.GetClass() == "PCB_VIA" and abs(at(t)[0] - 48.12) < 0.01]),
     "layer changes and other layers"),
    ("via in a solder pad", "copper", via(78.6, 62.2), "vias in or against a pad"),
    ("vias without solder mask", "copper", open_vias, "vias covered with solder mask"),
    ("no ground via near LCD_CS", "copper", no_vias("GND", 68.0, 22.0, 80.0, 34.0), "signal via to the next ground via"),
    ("no stitching in the lower left corner", "copper", no_vias("GND", 0.0, 150.0, 30.0, 178.0), "ground copper to the next ground via"),
    ("track on the back under a case post", "copper", track("BOOT", pcbnew.B_Cu, (42.0, 141.0), (48.0, 141.0)), "tracks and vias on the back under the case posts"),
    ("track in the antenna area", "copper", track("GND", pcbnew.B_Cu, (70.0, 5.0), (76.0, 5.0)), "copper inside the antenna area"),
    ("print over a pad", "copper", ink(53.0 + 1.46, 10.4), "ink on a pad, front"),
    ("track with a sharp corner", "copper", track("BOOT", pcbnew.F_Cu, (60.0, 80.0), (64.0, 80.0), (61.0, 81.0)), "corners sharper than 90"),
]


def edit(name: str, old: str, new: str, count: int = 1):
    """Changes the text of one file for the board maker; old is a pattern."""
    def f(folder: Path) -> None:
        p = folder / name
        text, n = re.subn(old, new, p.read_text(encoding="utf-8"), count=count)
        if not n:
            raise SystemExit(f"planted fault: nothing like {old} in {name}")
        p.write_text(text, encoding="utf-8")
    return f


def swap_files(a: str, b: str):
    def f(folder: Path) -> None:
        x, y = (folder / a).read_bytes(), (folder / b).read_bytes()
        (folder / a).write_bytes(y)
        (folder / b).write_bytes(x)
    return f


FAB_FAULTS = [
    ("files: one plated hole missing", edit("holes-plated.drl", r"\nX[\d.]+Y[\d.]+\n", "\n"), "holes, plated"),
    ("files: layers 2 and 3 swapped", swap_files("layer-2-ground.gbr", "layer-3-supplies.gbr"), "files, each with its own function"),
    ("files: outline 1 mm too long", edit("outline.gbr", r"Y178000000", "Y179000000", 0), "outline: size"),
    ("files: one copper area missing on layer 3", edit("layer-3-supplies.gbr", r"G36\*[^%]*?G37\*", "", 1), "layer-3-supplies.gbr: copper area"),
    ("files: C9 missing in the placement file", edit("pick-and-place.csv", r"\nC9,.*", ""), "parts in the placement file"),
    ("files: wrong quantity of 100 kOhm", edit("bom.csv", r"(R7 R15 R16 R17 R18),5", r"\1,4"), "quantities equal"),
    ("files: the order notes name a folder of this computer", edit("order-notes.md", r"\A", "file:///" + "home/somebody/board\n"), "files that name a folder"),
]


def fab_faults(tmp: Path, out: list[str]) -> int:
    """Damaged copies of ../output/fab/, read back against the undamaged board."""
    missed = 0
    board = pcbnew.LoadBoard(str(lay_fab.BOARD))
    good = lay_fab.FAB
    for i, (name, change, want) in enumerate(FAB_FAULTS):
        lay_fab.FAB = tmp / f"fab{i}"
        shutil.copytree(good, lay_fab.FAB)
        change(lay_fab.FAB)
        bad = [r[0] for r in lay_fab.read_back(board, tmp) if not r[3]]
        hit = any(want in b for b in bad)
        missed += not hit
        print(("found   " if hit else "MISSED  ") + name + f" ({len(bad)} checks failed)", flush=True)
        out.append(f"| {name} | {'yes' if hit else '**no**'} | {len(bad)}, {'first the expected one: ' + want if hit else '; '.join(bad[:3])} |")
    lay_fab.FAB = good
    return missed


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
            if kind in ("table", "stale"):
                change(rows)
            write_table(rows, table)
            build(base, table)
            if kind in ("board", "copper"):
                file = base / f"{D.NAME}.kicad_pcb"
                board = pcbnew.LoadBoard(str(file))
                change(board)
                if kind == "copper":
                    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
                pcbnew.SaveBoard(str(file), board, True)
            c = Checker(base, table, drc=kind == "board", copper=kind in ("copper", "stale"))          # only what the fault needs: it saves minutes
            c.run()
            bad = [r[1] for r in c.rows if not r[4]]
            hit = any(want in b for b in bad)
            missed += not hit
            print(("found   " if hit else "MISSED  ") + name + f" ({len(bad)} checks failed)" + ("" if hit else ": " + "; ".join(bad)), flush=True)
            out.append(f"| {name} | {'yes' if hit else '**no**'} | {len(bad)}, first the expected one: {want} |" if hit else f"| {name} | **no** | {'; '.join(bad[:3])} |")
        missed += fab_faults(Path(tmp), out)
    n = len(FAULTS) + len(FAB_FAULTS)
    out += ["", f"{n} faults, {missed} missed.", ""]
    D.OUTPUT.mkdir(exist_ok=True)
    (D.OUTPUT / "planted-faults.md").write_text("\n".join(out), encoding="utf-8")
    print(f"{n} faults, {missed} missed")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
