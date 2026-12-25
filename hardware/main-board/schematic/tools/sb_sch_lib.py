#!/usr/bin/env python3
"""Writes KiCad schematic files for the soundbox main board.

Adapted from the schematic tools of an earlier board by the same owner: the same symbol extraction,
fixed uuids, kicad-cli upgrade, ERC and netlist export. New here: parts can be rotated, parts are joined by drawn wires
instead of one label per pin, junctions are placed by calculation, and every part carries maker, part number and
datasheet fields.

Units: one grid step "u" is 1.27 mm. All positions given to a Sheet are in u. Screen y grows downwards.
"""

from __future__ import annotations

import re
import subprocess
import uuid
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

SYMBOL_DIR = Path("/usr/share/kicad/symbols")
NAMESPACE = uuid.UUID("5b0f3a52-0000-4000-8000-202612250001")
PROJECT_NAME = "soundbox-main"
SYM_LIB = "soundbox"
FP_LIB = "soundbox"
U = 1.27


def det_uuid(key: str) -> str:
    return str(uuid.uuid5(NAMESPACE, key))


def fnum(v: float) -> str:
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("", "-0") else s


def mm(v: float) -> str:
    return fnum(round(v * U, 4))


def esc(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', "'").replace("\n", "\\n")


# ------------------------------------------------------------------------------------------------ symbols
def extract_symbol(lib: str, name: str, rename_to: str | None = None) -> str:
    """Copy a stock KiCad symbol into the project library, unchanged except for its name."""
    text = (SYMBOL_DIR / f"{lib}.kicad_sym").read_text(encoding="utf-8")
    start = text.find(f'\n\t(symbol "{name}"')
    if start < 0:
        raise KeyError(f"{name} not in {lib}")
    end = text.find('\n\t(symbol "', start + 5)
    block = text[start:end] if end > 0 else text[: text.rfind(")")]
    if "(extends " in block:
        raise ValueError(f"{name} extends another symbol")
    final = rename_to or name
    block = block.replace(f'(symbol "{name}', f'(symbol "{final}')
    block = block.replace(f'(symbol "{final}"', f'(symbol "{SYM_LIB}:{final}"', 1)
    return block.strip("\n")


@dataclass
class Pin:
    number: str
    name: str
    ptype: str
    x: float          # u, symbol space, y up
    y: float
    angle: int


PIN_RE = re.compile(
    r"\(pin\s+(\w+)\s+\w+\s*(?:\(hide\s+yes\)\s*)?\(at\s+([-\d.]+)\s+([-\d.]+)\s+(\d+)\)\s*\(length\s+[-\d.]+\)"
    r"[\s\S]*?\(name\s+\"([^\"]*)\"[\s\S]*?\(number\s+\"([^\"]*)\"")


def parse_pins(block: str) -> dict[str, Pin]:
    return {m[6]: Pin(m[6], m[5], m[1], float(m[2]) / U, float(m[3]) / U, int(m[4])) for m in PIN_RE.finditer(block)}


# ------------------------------------------------------------------------------------------------ sheets
@dataclass
class Placed:
    ref: str
    x: float
    y: float
    rot: int
    mirror: bool
    pins: dict[str, Pin]

    def p(self, number: str) -> tuple[float, float]:
        """Absolute position of a pin tip, in u."""
        pin = self.pins[str(number)]
        dx, dy = pin.x, -pin.y
        if self.mirror:
            dx = -dx
        for _ in range((self.rot // 90) % 4):
            dx, dy = dy, -dx
        return round(self.x + dx, 3), round(self.y + dy, 3)


class Sheet:
    def __init__(self, key: str, title: str, page: int, root_uuid: str, symbols: dict[str, str], notes: list[str]):
        self.key, self.title, self.page, self.root_uuid = key, title, page, root_uuid
        self.symbols = symbols
        self.sheet_uuid = det_uuid(f"sheet/{key}")
        self.notes = notes
        self.used: dict[str, str] = {}
        self.body: list[str] = []
        self.segments: list[tuple[tuple[float, float], tuple[float, float]]] = []
        self.pin_points: list[tuple[float, float]] = []
        self.label_points: list[tuple[float, float]] = []
        self.n_flag = 0
        self.n_pwr = 0

    # -------------------------------------------------------------------------------------- parts
    def sym(self, ref: str, name: str, x: float, y: float, rot: int = 0, mirror: bool = False, value: str = "",
            footprint: str = "", fields: dict[str, str] | None = None, show: tuple[str, ...] = (),
            ref_at: tuple[float, float, str] = (0, -4, "c"), val_at: tuple[float, float, str] = (0, 4, "c"),
            in_bom: bool = True, on_board: bool = True, hide_ref: bool = False, hide_value: bool = False,
            datasheet: str = "", description: str = "", size: float = 1.27) -> Placed:
        lib_id = f"{SYM_LIB}:{name}"
        block = self.symbols[name]
        self.used[lib_id] = block
        pins = parse_pins(block)
        placed = Placed(ref, x, y, rot, mirror, pins)
        fang = 90 if rot in (90, 270) else 0
        props = [("Reference", ref, ref_at, hide_ref), ("Value", value, val_at, hide_value),
                 ("Footprint", f"{FP_LIB}:{footprint}" if footprint else "", (0, 0, "c"), True),
                 ("Datasheet", datasheet, (0, 0, "c"), True), ("Description", description, (0, 0, "c"), True)]
        extra_y = val_at[1]
        for k, v in (fields or {}).items():
            if k in show:
                extra_y += 1.7
                props.append((k, v, (val_at[0], extra_y, val_at[2]), False))
            else:
                props.append((k, v, (0, 0, "c"), True))
        out = ["\t(symbol\n", f'\t\t(lib_id "{lib_id}")\n', f"\t\t(at {mm(x)} {mm(y)} {rot})\n"]
        if mirror:
            out.append("\t\t(mirror y)\n")
        out.append("\t\t(unit 1)\n\t\t(exclude_from_sim no)\n"
                   f"\t\t(in_bom {'yes' if in_bom else 'no'})\n\t\t(on_board {'yes' if on_board else 'no'})\n"
                   f'\t\t(dnp no)\n\t\t(uuid "{det_uuid(f"{self.key}/sym/{ref}")}")\n')
        for pname, pval, (dx, dy, just), hide in props:
            j = {"l": " (justify left)", "r": " (justify right)", "c": ""}[just]
            if (mirror or rot == 90) and just in "lr":      # KiCad turns the alignment round with the part
                j = {"l": " (justify right)", "r": " (justify left)"}[just]
            out.append(f'\t\t(property "{pname}" "{esc(pval)}"\n\t\t\t(at {mm(x + dx)} {mm(y + dy)} {fang})\n'
                       f"\t\t\t(effects (font (size {size} {size})){j}{' (hide yes)' if hide else ''})\n\t\t)\n")
        for n in sorted(pins, key=lambda s: (len(s), s)):
            out.append(f'\t\t(pin "{n}"\n\t\t\t(uuid "{det_uuid(f"{self.key}/pin/{ref}/{n}")}")\n\t\t)\n')
        out.append(f'\t\t(instances\n\t\t\t(project "{PROJECT_NAME}"\n'
                   f'\t\t\t\t(path "/{self.root_uuid}/{self.sheet_uuid}"\n\t\t\t\t\t(reference "{ref}")\n'
                   "\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n")
        self.body.append("".join(out))
        self.pin_points += [placed.p(n) for n in pins]
        return placed

    # -------------------------------------------------------------------------------------- wires and labels
    def w(self, *pts: tuple[float, float]) -> None:
        for a, b in zip(pts, pts[1:]):
            a, b = (round(a[0], 3), round(a[1], 3)), (round(b[0], 3), round(b[1], 3))
            if a == b:
                continue
            if a[0] != b[0] and a[1] != b[1]:
                raise ValueError(f"{self.key}: wire {a} to {b} is not square")
            self.segments.append((a, b))

    def _label(self, kind: str, net: str, x: float, y: float, d: str, shape: str = "passive") -> None:
        ang = {"r": 0, "u": 90, "l": 180, "d": 270}[d]
        just = {"r": "left", "u": "left", "l": "right", "d": "right"}[d]
        uid = det_uuid(f"{self.key}/{kind}/{net}/{x}/{y}")
        self.label_points.append((round(x, 3), round(y, 3)))
        if kind == "label":
            self.body.append(f'\t(label "{net}"\n\t\t(at {mm(x)} {mm(y)} {ang})\n'
                             f"\t\t(effects (font (size 1.27 1.27)) (justify {just} bottom))\n"
                             f'\t\t(uuid "{uid}")\n\t)\n')
        else:
            self.body.append(f'\t(global_label "{net}"\n\t\t(shape {shape})\n\t\t(at {mm(x)} {mm(y)} {ang})\n'
                             f"\t\t(effects (font (size 1.27 1.27)) (justify {just}))\n"
                             f'\t\t(uuid "{uid}")\n\t)\n')

    def lab(self, net: str, x: float, y: float, d: str = "r") -> None:
        """Local label: the net stays on this sheet."""
        self._label("label", net, x, y, d)

    def glab(self, net: str, x: float, y: float, d: str = "r", shape: str = "passive") -> None:
        """Global label: the net also appears on another sheet."""
        self._label("global_label", net, x, y, d, shape)

    def nc(self, *pts: tuple[float, float]) -> None:
        for x, y in pts:
            self.body.append(f'\t(no_connect\n\t\t(at {mm(x)} {mm(y)})\n\t\t(uuid "{det_uuid(f"{self.key}/nc/{x}/{y}")}")\n\t)\n')

    def pwr(self, net: str, x: float, y: float, left: bool = False, down: bool = False) -> None:
        """Power symbol; the symbol name in the project library is the net name. left: drawn to the left of a pin;
        down: drawn under a test pad."""
        self.n_pwr += 1
        gnd = net == "GND"
        if left:
            rot, val = (270 if gnd else 90), (-2.4 - 0.55 * len(net), 0, "c")
        elif down and not gnd:
            rot, val = 180, (0, 2.9, "c")
        else:
            rot, val = 0, (0, 2.9 if gnd else -2.9, "c")
        self.sym(f"#PWR{self.page}{self.n_pwr:02d}", net, x, y, rot=rot, value=net, hide_ref=True, val_at=val, description="power net")

    def gnd(self, x: float, y: float, left: bool = False) -> None:
        self.pwr("GND", x, y, left)

    def flag(self, x: float, y: float) -> None:
        self.n_flag += 1
        self.sym(f"#FLG{self.page}{self.n_flag:02d}", "PWR_FLAG", x, y, value="PWR_FLAG", hide_ref=True,
                 val_at=(0, -3.2, "c"), size=1.0, description="tells ERC that this net is fed through passive pins")

    def text(self, s: str, x: float, y: float, size: float = 1.5, bold: bool = False) -> None:
        self.body.append(f'\t(text "{esc(s)}"\n\t\t(exclude_from_sim no)\n\t\t(at {mm(x)} {mm(y)} 0)\n'
                         f"\t\t(effects (font (size {size} {size}){' (thickness 0.3) (bold yes)' if bold else ''}) (justify left top))\n"
                         f'\t\t(uuid "{det_uuid(f"{self.key}/text/{x}/{y}/{s[:30]}")}")\n\t)\n')

    def box(self, x1: float, y1: float, x2: float, y2: float, title: str = "") -> None:
        """Dashed frame round one block, with its title inside the top left corner."""
        self.body.append(f"\t(rectangle\n\t\t(start {mm(x1)} {mm(y1)})\n\t\t(end {mm(x2)} {mm(y2)})\n"
                         "\t\t(stroke (width 0.15) (type dash) (color 120 120 120 1))\n\t\t(fill (type none))\n"
                         f'\t\t(uuid "{det_uuid(f"{self.key}/box/{x1}/{y1}")}")\n\t)\n')
        if title:
            self.text(title, x1 + 1, y1 + 1, 1.8, bold=True)

    # -------------------------------------------------------------------------------------- output
    def _wire_body(self) -> str:
        out = []
        for a, b in self.segments:
            out.append(f"\t(wire\n\t\t(pts\n\t\t\t(xy {mm(a[0])} {mm(a[1])}) (xy {mm(b[0])} {mm(b[1])})\n\t\t)\n"
                       "\t\t(stroke (width 0) (type default))\n"
                       f'\t\t(uuid "{det_uuid(f"{self.key}/wire/{a}/{b}")}")\n\t)\n')
        ends: dict[tuple[float, float], int] = defaultdict(int)
        for a, b in self.segments:
            ends[a] += 1
            ends[b] += 1
        for p in self.pin_points:
            ends[p] += 1
        for p, n in sorted(ends.items()):
            through = sum(1 for a, b in self.segments if p not in (a, b) and
                          min(a[0], b[0]) <= p[0] <= max(a[0], b[0]) and min(a[1], b[1]) <= p[1] <= max(a[1], b[1]))
            if n + 2 * through >= 3:
                out.append(f'\t(junction\n\t\t(at {mm(p[0])} {mm(p[1])})\n\t\t(diameter 0)\n\t\t(color 0 0 0 0)\n'
                           f'\t\t(uuid "{det_uuid(f"{self.key}/junction/{p}")}")\n\t)\n')
        return "".join(out)

    def render(self) -> str:
        libs = "".join("".join(f"\t\t{line}\n" for line in b.splitlines()) for _, b in sorted(self.used.items()))
        comments = "".join(f'\t\t(comment {i + 1} "{esc(c)}")\n' for i, c in enumerate(self.notes))
        return ('(kicad_sch\n\t(version 20250114)\n\t(generator "eeschema")\n\t(generator_version "9.0")\n'
                f'\t(uuid "{det_uuid(f"page/{self.key}")}")\n\t(paper "A3")\n\t(title_block\n\t\t(title "{esc(self.title)}")\n'
                f'\t\t(date "2026-12-25")\n\t\t(rev "A draft")\n\t\t(company "UPI soundbox, main board")\n{comments}\t)\n'
                f"\t(lib_symbols\n{libs}\t)\n" + self._wire_body() + "".join(self.body) + ")\n")


# ------------------------------------------------------------------------------------------------ kicad-cli
def run(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)} failed:\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout


def upgrade(path: Path) -> None:
    run(["kicad-cli", "sch", "upgrade", str(path)])


def erc(root_sch: Path, report: Path) -> tuple[int, int, str]:
    """Run ERC with every severity shown. Returns (errors, warnings, report text)."""
    run(["kicad-cli", "sch", "erc", "--severity-all", "--format", "report", "--output", str(report), str(root_sch)])
    text = report.read_text(encoding="utf-8")
    m = re.search(r"ERC messages: (\d+)\s+Errors (\d+)\s+Warnings (\d+)", text)
    if not m:
        raise RuntimeError("ERC report not understood")
    return int(m[2]), int(m[1]) - int(m[2]), text


def export_netlist(root_sch: Path, out_file: Path) -> None:
    run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadsexpr", "--output", str(out_file), str(root_sch)])


def write_symbol_lib(path: Path, blocks: dict[str, str]) -> None:
    out = '(kicad_symbol_lib\n\t(version 20241209)\n\t(generator "soundbox_generator")\n\t(generator_version "9.0")\n'
    for name, block in sorted(blocks.items()):
        body = block.replace(f'(symbol "{SYM_LIB}:{name}"', f'(symbol "{name}"', 1)
        out += "".join(f"\t{line}\n" for line in body.splitlines())
    path.write_text(out + ")\n", encoding="utf-8")


def write_lib_tables(folder: Path) -> None:
    (folder / "sym-lib-table").write_text(
        f'(sym_lib_table\n\t(version 7)\n\t(lib (name "{SYM_LIB}") (type "KiCad") (uri "${{KIPRJMOD}}/{SYM_LIB}.kicad_sym") '
        '(options "") (descr "Main board symbols, written by tools/"))\n)\n', encoding="utf-8")
    (folder / "fp-lib-table").write_text(
        f'(fp_lib_table\n\t(version 7)\n\t(lib (name "{FP_LIB}") (type "KiCad") (uri "${{KIPRJMOD}}/{FP_LIB}.pretty") '
        '(options "") (descr "Main board footprints, written by tools/"))\n)\n', encoding="utf-8")
