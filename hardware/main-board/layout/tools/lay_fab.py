#!/usr/bin/env python3
"""Writes the files for the board maker to ../output/fab/ and reads them back against the KiCad board.

    python3 tools/lay_fab.py          exit code 0 only when the read-back agrees. Needs gerbv for the copper comparison.

Nothing is ordered or sent by this script. Coordinates in all files: origin at the lower left corner of the board, x right, y up, mm.
"""

from __future__ import annotations

import csv
import io
import math
import re
import subprocess
import sys
import tempfile
import zipfile
import zlib
from collections import Counter
from pathlib import Path

import pcbnew
from PIL import Image
from shapely.ops import unary_union

import lay_data as D
from lay_build import xy
from lay_route_check import Copper

FAB = D.OUTPUT / "fab"
BOARD = D.KICAD / f"{D.NAME}.kicad_pcb"
LAYERS = [("F.Cu", "layer-1-front-copper.gbr", "Copper,L1,Top"), ("In1.Cu", "layer-2-ground.gbr", "Copper,L2,Inr"), ("In2.Cu", "layer-3-supplies.gbr", "Copper,L3,Inr"),
          ("B.Cu", "layer-4-back-copper.gbr", "Copper,L4,Bot"), ("F.Mask", "mask-front.gbr", "Soldermask,Top"), ("B.Mask", "mask-back.gbr", "Soldermask,Bot"),
          ("F.Paste", "paste-front.gbr", "Paste,Top"), ("F.Silkscreen", "print-front.gbr", "Legend,Top"), ("B.Silkscreen", "print-back.gbr", "Legend,Bot"),
          ("Edge.Cuts", "outline.gbr", "Profile,NP")]
HAND = ("SW", "J3")               # soldered after the reflow
DATE = "2026-12-25T00:00:00"      # fixed, so that the same board gives the same files


def run(*args: str) -> None:
    r = subprocess.run(["kicad-cli", *args], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"kicad-cli {' '.join(args[:3])}: {r.stderr or r.stdout}")


def steady(text: str) -> str:
    """The same text without the time of day."""
    text = re.sub(r"(%TF\.CreationDate,)[^*]*", rf"\g<1>{DATE}", text)
    text = re.sub(r"(; #@! TF\.CreationDate,).*", rf"\g<1>{DATE}", text)
    text = re.sub(r"(G04 Created by KiCad \(PCBNEW [^)]*\)) date [^*]*", r"\g<1>", text)
    text = re.sub(r"(; DRILL file \{?KiCad [^}\n]*?\}?) date .*", r"\g<1>", text)
    return re.sub(r"(Created on|created on|Date:?) .*", r"\g<1> " + DATE[:10], text)


def plots(tmp: Path) -> None:
    run("pcb", "export", "gerbers", "--layers", ",".join(la for la, *_ in LAYERS), "--use-drill-file-origin", "--no-protel-ext", "--subtract-soldermask",
        "-o", str(tmp / "g") + "/", str(BOARD))
    for la, name, _ in LAYERS:
        src = tmp / "g" / f"{D.NAME}-{la.replace('.', '_')}.gbr"
        (FAB / name).write_text(steady(src.read_text(encoding="utf-8")), encoding="utf-8")
    run("pcb", "export", "drill", "--excellon-separate-th", "--drill-origin", "plot", "--generate-map", "--map-format", "pdf", "-o", str(tmp / "d") + "/", str(BOARD))
    for kind, name in (("PTH", "holes-plated"), ("NPTH", "holes-bare")):
        (FAB / f"{name}.drl").write_text(steady((tmp / "d" / f"{D.NAME}-{kind}.drl").read_text(encoding="utf-8")), encoding="utf-8")
        (FAB / f"{name}-map.pdf").write_bytes(steady_pdf((tmp / "d" / f"{D.NAME}-{kind}-drl_map.pdf").read_bytes()))
    for side, layers, more in (("front", "Edge.Cuts,F.Fab,F.Silkscreen", ()), ("back", "Edge.Cuts,B.Fab,B.Silkscreen", ("--mirror",))):
        run("pcb", "export", "pdf", "--mode-single", "--black-and-white", "--sketch-pads-on-fab-layers", "--include-border-title", "--no-property-popups", *more, "--layers", layers,
            "-o", str(tmp / f"{side}.pdf"), str(BOARD))
        (FAB / f"assembly-{side}.pdf").write_bytes(steady_pdf((tmp / f"{side}.pdf").read_bytes()))
    for f in D.KICAD.glob("*.kicad_prl"):
        f.unlink()


def steady_pdf(data: bytes) -> bytes:
    """The same drawing without the time of day; the length stays, so the PDF's own table of positions stays right."""
    return re.sub(rb"(Date \(D:)[\d:]+", lambda m: m[1] + b"2026:12:25:00:00:00"[:len(m[0]) - len(m[1])], data)


def lists(board) -> None:
    parts = D.read_netlist()
    rows = []
    for f in sorted(board.GetFootprints(), key=lambda f: (re.sub(r"\d", "", f.GetReference()), int(re.sub(r"\D", "", f.GetReference()) or 0))):
        r = f.GetReference()
        if r in parts and "exclude_from_bom" not in parts[r].attrs:
            x, y = xy(f.GetPosition())
            how = "by hand, after the reflow" if r.startswith(HAND) else "reflow"
            rows.append([r, parts[r].fields["MPN"], f.GetFPIDAsString().split(":")[1], f"{x:.3f}", f"{D.H - y:.3f}", f"{f.GetOrientationDegrees() % 360:g}", "back" if f.IsFlipped() else "front", how])
    for r, f in sorted((f.GetReference(), f) for f in board.GetFootprints() if f.GetReference().startswith("FID")):
        x, y = xy(f.GetPosition())
        rows.append([r, "", "fiducial, bare copper 1 mm", f"{x:.3f}", f"{D.H - y:.3f}", "0", "front", "camera mark, no part"])
    write(FAB / "pick-and-place.csv", ["Reference", "Part number", "Footprint", "X mm", "Y mm", "Rotation deg, counter-clockwise", "Side", "Mounting"], rows)
    out = []
    with (D.SCHEMATIC / "output" / "bom.csv").open(encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            where = "off the board" if r["Footprint"] == "off the board" else "by hand, after the reflow" if r["References"].startswith(HAND) else "reflow"
            out.append([r["References"], r["Quantity"], r["Part number"], r["Maker"], r["Value"], r["Footprint"], where, r["Bought with it"]])
    write(FAB / "bom.csv", ["References", "Quantity for one device", "Part number", "Maker", "Value", "Footprint", "Mounting", "Bought with it"], out)


def write(path: Path, head: list[str], rows: list[list[str]]) -> None:
    s = io.StringIO()
    w = csv.writer(s, lineterminator="\n")
    w.writerow(head)
    w.writerows(rows)
    path.write_text(s.getvalue(), encoding="utf-8")


def notes(holes: Counter) -> None:
    R = D.RULE
    t = [f"# Order notes, {D.NAME}", "", "Written by `tools/lay_fab.py`. The reasons are in `layout/fabrication.md`.", "",
         "| Item | Value |", "|---|---|",
         f"| Board | {D.W:g} x {D.H:g} mm, 4 layers, cut-out {D.W - D.CUT_X:g} x {D.CUT_Y:g} mm in the upper right corner, milled |",
         "| Material | FR-4, flammability class UL 94 V-0. **Send the certificate with the boards** |",
         f"| Thickness | {D.THICKNESS:.2f} mm finished (1.6 class) |",
         "| Finish | ENIG, lead-free, RoHS |", "| Solder mask, print | Green, white. Mask covers all vias on both sides |",
         f"| Smallest track and gap | {R['pair_track']:.2f} mm (USB pair only), else {R['track']:.2f}; gap {R['clearance']:.2f} mm |",
         f"| Vias | {R['drill']:.2f} mm finished hole, {R['via']:.2f} mm pad |",
         "| Impedance | D+ and D- on layer 1, 0.16 mm tracks, 0.20 mm gap, 90 ohm ±10 %, reference layer 2 |",
         "| Electrical test | Every net, against the netlist in the Gerber files |", "",
         "## Layers", "", "| File | Layer | Copper or material, mm |", "|---|---|---|"]
    names = {"F.Cu": LAYERS[0][1], "In1.Cu": LAYERS[1][1], "In2.Cu": LAYERS[2][1], "B.Cu": LAYERS[3][1]}
    t += [f"| {names.get(n, '')} | {n if k == 'copper' else k} | {v:g} |" for n, k, v in D.STACK]
    t += ["", "## Holes", "", "| Finished size, mm | Plated | Count | Tolerance |", "|---|---|---|---|"]
    ask = {(1.2, True): "±0.05 (keys)", (1.8, False): "±0.05 (keys)", (1.0, True): "±0.05 (J3)"}
    t += [f"| {d:g}{' slot' if slot else ''} | {'yes' if pl else 'no'} | {n} | {ask.get((d, pl), '±0.10')} |" for (d, pl, slot), n in sorted(holes.items())]
    t += ["", "## Assembly", "",
          "1. One reflow, front side only, lead-free, peak 240 to 245 °C, never over 250 °C. The module sees one reflow only. No water wash.",
          "2. By hand afterwards: SW1 to SW16 on the front, J3 on the back. No flux inside the switches.",
          "3. U1: do not change the module, its shield or its antenna. The antenna stands over the upper board edge.",
          "4. Panel with borders on both long sides, separated by milling. No tab beside J1, U1 or a 1206 or 1210 capacitor.",
          "5. The round pads on the back are test pads. No part goes there.", "",
          "## Questions to answer before the order", "",
          "1. Hole tolerance ±0.05 mm for the key holes and J3.", "2. 0.19 mm from the two bare 0.65 mm pegs of J1 to its outer pads, as in the maker's land pattern.",
          "3. Do you assemble VQFN-HR 2 x 2 mm, USON 1 x 2.5 mm and TQFN 3 x 3 mm, all 0.5 mm pitch, on a 90 x 178 mm board, with X-ray?",
          "   The pages give 250 x 250 mm and 150 x 150 mm as the largest size, and 0.5 mm and 0.65 mm as the smallest QFN pitch.",
          "4. V-0 certificate of the laminate, and its UL file number.",
          "5. For five boards: do you source the resistors and capacitors, or accept strips shorter than 12 inches?", ""]
    (FAB / "order-notes.md").write_text("\n".join(t), encoding="utf-8")


# ---------------------------------------------------------------- read back
def gerber(path: Path) -> dict:
    """A small Gerber reader: function, unit, extents of all drawn points, flashes by aperture."""
    s = path.read_text(encoding="utf-8")
    fmt = re.search(r"%FSLAX(\d)(\d)Y\d\d\*%", s)
    k = 10 ** -int(fmt[2])
    x = y = 0.0
    xs, ys, flashes, ap = [], [], 0, ""
    for m in re.finditer(r"(?m)^(?:G0[123])?(?:X(-?\d+))?(?:Y(-?\d+))?(?:I-?\d+)?(?:J-?\d+)?D0([123])\*$|^D(\d\d+)\*$", s):
        if m[4]:
            ap = m[4]
            continue
        x, y = float(m[1]) * k if m[1] else x, float(m[2]) * k if m[2] else y
        xs.append(x)
        ys.append(y)
        flashes += m[3] == "3"
    return {"function": re.search(r"%TF\.FileFunction,([^*]*)\*%", s)[1], "mm": "%MOMM*%" in s, "box": (min(xs), min(ys), max(xs), max(ys)) if xs else None, "flashes": flashes}


def excellon(path: Path) -> Counter:
    s = path.read_text(encoding="utf-8")
    head, body = s.split("\n%\n", 1)
    size = {t: float(d) for t, d in re.findall(r"(?m)^T(\d+)C([\d.]+)", head)}
    out: Counter = Counter()
    tool = ""
    for line in body.splitlines():
        if m := re.fullmatch(r"T(\d+)", line):
            tool = m[1]
        elif re.match(r"X-?[\d.]+Y-?[\d.]+G85", line):
            out[size[tool], True] += 1
        elif re.match(r"X-?[\d.]+Y-?[\d.]+$", line):
            out[size[tool], False] += 1
    return out


def board_holes(board) -> Counter:
    """(smaller size, plated, slot) -> count"""
    out: Counter = Counter()
    for t in board.GetTracks():
        if t.GetClass() == "PCB_VIA":
            out[round(t.GetDrillValue() / 1e6, 3), True, False] += 1
    for f in board.GetFootprints():
        for p in f.Pads():
            d = p.GetDrillSize()
            if d.x:
                out[round(min(d.x, d.y) / 1e6, 3), p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH, d.x != d.y] += 1
    return out


def etched(path: Path, tmp: Path, dpi: int = 500) -> float:
    """Copper area in mm² in gerbv's picture of the file."""
    png = tmp / (path.stem + ".png")
    subprocess.run(["gerbv", "-x", "png", "-D", str(dpi), "-b", "#000000", "-f", "#ffffffff", "-o", str(png), str(path)], check=True, capture_output=True)
    Image.MAX_IMAGE_PIXELS = None
    h = Image.open(png).convert("L").histogram()
    return sum(i * n for i, n in enumerate(h)) / 255 * (25.4 / dpi) ** 2


def paths_inside(data: bytes) -> bool:
    """Does a file name a folder of the computer that wrote it? Looks into the packed parts of a PDF too."""
    parts = [data]
    for m in re.finditer(rb"stream\r?\n(.*?)endstream", data, re.S):
        try:
            parts.append(zlib.decompressobj().decompress(m[1]))
        except zlib.error:
            pass
    return any(re.search(rb"file://+\w|/home/|/Users/|[A-Z]:\\\\Users", p) for p in parts)


def read_back(board, tmp: Path) -> list[tuple[str, str, str, bool]]:
    rows = []
    add = lambda what, seen, want, ok: rows.append((what, str(seen), str(want), bool(ok)))
    g = {name: gerber(FAB / name) for _, name, _ in LAYERS}
    add("files, each with its own function", " ".join(sorted({v["function"].split(",")[0] for v in g.values()})), f"{len(LAYERS)} functions", all(g[n]["function"] == fn for _, n, fn in LAYERS))
    add("unit", "mm" if all(v["mm"] for v in g.values()) else "mixed", "mm", all(v["mm"] for v in g.values()))
    cu = [n for n, v in g.items() if v["function"].startswith("Copper")]
    add("copper layers", len(cu), board.GetCopperLayerCount(), len(cu) == board.GetCopperLayerCount() == 4)
    b = g["outline.gbr"]["box"]
    add("outline: lower left corner", f"{b[0]:.3f}, {b[1]:.3f}", "0, 0", math.dist(b[:2], (0, 0)) < 0.002)
    add("outline: size", f"{b[2] - b[0]:.3f} x {b[3] - b[1]:.3f}", f"{D.W:g} x {D.H:g}", abs(b[2] - b[0] - D.W) < 0.002 and abs(b[3] - b[1] - D.H) < 0.002)
    for n in cu:
        q = g[n]["box"]
        add(f"{n} inside the outline", f"{q[0]:.2f} to {q[2]:.2f}, {q[1]:.2f} to {q[3]:.2f}", "0.5 from the edge", q[0] > 0.49 and q[1] > 0.49 and q[2] < D.W - 0.49 and q[3] < D.H - 0.49)
    want = board_holes(board)
    for kind, plated in (("plated", True), ("bare", False)):
        seen = excellon(FAB / f"holes-{kind}.drl")
        ask = Counter({(d, s): n for (d, p, s), n in want.items() if p == plated})
        add(f"holes, {kind}", ", ".join(f"{n} x {d:g}{' slot' if s else ''}" for (d, s), n in sorted(seen.items())), sum(ask.values()), seen == ask)
    c = Copper(board)
    for la, n in (("F", LAYERS[0][1]), ("L2", LAYERS[1][1]), ("L3", LAYERS[2][1]), ("B", LAYERS[3][1])):
        nameless = [p[3] for p in c.all_pads if p[2] == la and not p[5] and not p[4]]          # bare holes carry no copper
        area = unary_union([s for (net, k), s in c.area.items() if k == la] + nameless).area
        seen = etched(FAB / n, tmp)
        add(f"{n}: copper area in an independent viewer, mm²", f"{seen:.0f}", f"{area:.0f} ±0.2 %", abs(seen / area - 1) < 0.002)
    with (FAB / "pick-and-place.csv").open(encoding="utf-8", newline="") as f:
        placed = [r["Reference"] for r in csv.DictReader(f) if r["Mounting"] != "camera mark, no part"]
    with (FAB / "bom.csv").open(encoding="utf-8", newline="") as f:
        bom = list(csv.DictReader(f))
    listed = [r for b_ in bom if b_["Mounting"] != "off the board" for r in b_["References"].split()]
    add("parts in the placement file and in the BOM", f"{len(placed)} and {len(listed)}", "the same parts", Counter(placed) == Counter(listed))
    wrong = [b_["References"] for b_ in bom if b_["Mounting"] != "off the board" and int(b_["Quantity for one device"]) != len(b_["References"].split())]
    add("quantities equal the number of references", " ".join(wrong) or "all", "all", not wrong)
    named = [p.name for p in sorted(FAB.iterdir()) if p.suffix != ".zip" and paths_inside(p.read_bytes())]
    add("files that name a folder of this computer", " ".join(named) or "none", "none", not named)
    return rows


def main() -> int:
    FAB.mkdir(parents=True, exist_ok=True)
    board = pcbnew.LoadBoard(str(BOARD))
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        plots(tmp)
        lists(board)
        notes(board_holes(board))
        rows = read_back(board, tmp)
    bad = sum(not r[3] for r in rows)
    text = ["# Read-back of the files for the board maker", "", "Written by `tools/lay_fab.py`: the Gerber, drill and list files, read again and compared with the KiCad board.", "",
            f"**{len(rows)} checks, {bad} failed.**", "", "| Check | In the files | On the board | |", "| --- | --- | --- | --- |"]
    text += [f"| {a} | {b} | {c} | {'ok' if ok else '**FAILED**'} |" for a, b, c, ok in rows]
    (D.OUTPUT / "fab-read-back.md").write_text("\n".join(text) + "\n", encoding="utf-8")
    target = FAB / f"{D.NAME}-fab.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for p in sorted(FAB.iterdir()):
            if p.suffix != ".zip":
                info = zipfile.ZipInfo(p.name, (2026, 12, 25, 0, 0, 0))
                info.compress_type, info.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
                z.writestr(info, p.read_bytes())
    for a, b, c, ok in rows:
        if not ok:
            print(f"FAILED  {a}: {b} (board: {c})")
    print(f"{len(list(FAB.iterdir())) - 1} files and {target.name}; read-back: {len(rows)} checks, {bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
