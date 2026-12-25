#!/usr/bin/env python3
"""Footprints of the main board (project library soundbox.pretty).

    python3 tools/sb_footprints.py

Two kinds:
1. OWN: drawn here from the maker's land pattern. Every number below is copied from the drawing named beside it (files in
   ../../datasheets/, PDF pages). Drawn because KiCad has none, or because KiCad's differs from the maker's drawing.
2. STOCK: byte copies of KiCad's own footprints (KiCad libraries, CC-BY-SA 4.0 with the KiCad exception), kept in the
   project so that a KiCad update cannot change the board. Each was compared with the maker's drawing by
   sb_footprint_check.py; the result is in ../output/footprint-check.md.

Origin 0,0 is the part centre, x to the right, y down, seen from the top.
"""

from __future__ import annotations

import json
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sb_sch_lib import FP_LIB, det_uuid, fnum, run  # noqa: E402

HERE = Path(__file__).resolve().parent.parent
PRETTY = HERE / "kicad" / f"{FP_LIB}.pretty"
STOCK_DIR = Path("/usr/share/kicad/footprints")

STOCK = {
    "ESP32-S3-WROOM-1": "RF_Module",
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": "Connector_USB",
    "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical": "Connector_JST",
    "R_0603_1608Metric": "Resistor_SMD",
    "R_1206_3216Metric": "Resistor_SMD",
    "TestPoint_Pad_D1.0mm": "TestPoint",
    "TestPoint_Pad_D1.5mm": "TestPoint",
}


class Fp:
    def __init__(self, name: str, desc: str, tags: str, smd: bool = True):
        self.name, self.desc, self.tags, self.smd = name, desc, tags, smd
        self.items: list[str] = []
        self.n = 0

    def _u(self) -> str:
        self.n += 1
        return det_uuid(f"fp/{self.name}/{self.n}")

    def pad(self, num: str, x: float, y: float, sx: float, sy: float, layers: str = '"F.Cu" "F.Paste" "F.Mask"', r: float = 0.05) -> None:
        ratio = min(0.25, r / min(sx, sy))
        self.items.append(f'(pad "{num}" smd roundrect (at {fnum(x)} {fnum(y)}) (size {fnum(sx)} {fnum(sy)}) (layers {layers}) '
                          f'(roundrect_rratio {fnum(ratio)}) (uuid "{self._u()}"))')

    def poly_pad(self, num: str, pts: list[tuple[float, float]], anchor: tuple[float, float], layers: str) -> None:
        """Pad of any shape. The anchor point must lie inside the copper."""
        ax, ay = anchor
        xy = " ".join(f"(xy {fnum(x - ax)} {fnum(y - ay)})" for x, y in pts)
        self.items.append(f'(pad "{num}" smd custom (at {fnum(ax)} {fnum(ay)}) (size 0.2 0.2) (layers {layers}) '
                          "(options (clearance outline) (anchor rect)) "
                          f'(primitives (gr_poly (pts {xy}) (width 0) (fill yes))) (uuid "{self._u()}"))')

    def hole(self, num: str, x: float, y: float, drill: float, dia: float) -> None:
        kind, layers = ("thru_hole", '"*.Cu" "*.Mask"') if num else ("np_thru_hole", '"*.Cu" "*.Mask"')
        self.items.append(f'(pad "{num}" {kind} circle (at {fnum(x)} {fnum(y)}) (size {fnum(dia)} {fnum(dia)}) (drill {fnum(drill)}) '
                          f'(layers {layers}) (uuid "{self._u()}"))')

    def line(self, layer: str, w: float, *pts: tuple[float, float]) -> None:
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            self.items.append(f'(fp_line (start {fnum(x1)} {fnum(y1)}) (end {fnum(x2)} {fnum(y2)}) (stroke (width {w}) (type solid)) '
                              f'(layer "{layer}") (uuid "{self._u()}"))')

    def rect(self, layer: str, w: float, x1: float, y1: float, x2: float, y2: float) -> None:
        self.line(layer, w, (x1, y1), (x2, y1), (x2, y2), (x1, y2), (x1, y1))

    def dot(self, x: float, y: float, layer: str = "F.SilkS") -> None:
        self.items.append(f'(fp_circle (center {fnum(x)} {fnum(y)}) (end {fnum(x + 0.1)} {fnum(y)}) (stroke (width 0.2) (type solid)) '
                          f'(fill no) (layer "{layer}") (uuid "{self._u()}"))')

    def text(self, layer: str, s: str, x: float, y: float, size: float = 0.8) -> None:
        self.items.append(f'(fp_text user "{s}" (at {fnum(x)} {fnum(y)} 0) (layer "{layer}") (uuid "{self._u()}") '
                          f"(effects (font (size {size} {size}) (thickness {fnum(size * 0.15)}))))")

    def keepout(self, name: str, x1: float, y1: float, x2: float, y2: float) -> None:
        self.items.append(f'(zone (net 0) (net_name "") (layers "F.Cu") (uuid "{self._u()}") (name "{name}") (hatch edge 0.5) '
                          "(connect_pads (clearance 0)) (min_thickness 0.25) "
                          "(keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour not_allowed) (footprints allowed)) "
                          "(fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) "
                          f"(polygon (pts (xy {fnum(x1)} {fnum(y1)}) (xy {fnum(x2)} {fnum(y1)}) (xy {fnum(x2)} {fnum(y2)}) (xy {fnum(x1)} {fnum(y2)}))))")

    def render(self, ref_y: float, val_y: float) -> str:
        def prop(k: str, v: str, y: float, layer: str, hide: bool) -> str:
            return (f'(property "{k}" "{v}" (at 0 {fnum(y)} 0) (layer "{layer}") {"(hide yes) " if hide else ""}(uuid "{self._u()}") '
                    "(effects (font (size 1 1) (thickness 0.15))))")
        body = "\n\t".join([prop("Reference", "REF**", ref_y, "F.SilkS", False), prop("Value", self.name, val_y, "F.Fab", False),
                            prop("Datasheet", "", 0, "F.Fab", True), prop("Description", self.desc, 0, "F.Fab", True),
                            f"(attr {'smd' if self.smd else 'through_hole'})", *self.items,
                            '(fp_text user "${REFERENCE}" (at 0 0 0) (layer "F.Fab") '
                            f'(uuid "{self._u()}") (effects (font (size 0.6 0.6) (thickness 0.09))))'])
        return (f'(footprint "{self.name}"\n\t(version 20241229)\n\t(generator "soundbox_generator")\n\t(generator_version "9.0")\n'
                f'\t(layer "F.Cu")\n\t(descr "{self.desc}")\n\t(tags "{self.tags}")\n\t{body}\n)\n')


CU_MASK, PASTE = '"F.Cu" "F.Mask"', '"F.Paste"'


def rpw0010a() -> tuple[Fp, float, float]:
    """TI RPW0010A, 4225183/A: ti-TPS2597-SLVSGG5D.pdf p.52 (copper) and p.53 (0.1 mm stencil)."""
    f = Fp("TI_RPW0010A_VQFN-HR-10_2x2mm", "TI RPW0010A VQFN-HR 10, land and stencil from ti-TPS2597-SLVSGG5D.pdf p.52-53", "TPS25974 RPW eFuse")
    for num, sx, sy in (("1", -1, -1), ("4", -1, 1), ("7", 1, 1), ("10", 1, -1)):
        # copper: 0.6 x 0.3 arm (x 0.6 to 1.2, y 0.55 to 0.85) and 0.25 wide leg (x 0.6 to 0.85) out to y 1.2
        pts = [(0.6, 0.55), (1.2, 0.55), (1.2, 0.85), (0.85, 0.85), (0.85, 1.2), (0.6, 1.2)]
        f.poly_pad(num, [(sx * x, sy * y) for x, y in pts], (sx * 0.725, sy * 0.7), CU_MASK)
        pst = [(0.6, 0.55), (1.2, 0.55), (1.2, 0.825), (0.825, 0.825), (0.825, 1.2), (0.6, 1.2)]
        f.poly_pad("", [(sx * x, sy * y) for x, y in pst], (sx * 0.7125, sy * 0.6875), PASTE)
    for num, x, y in (("2", -0.9, -0.225), ("3", -0.9, 0.225), ("8", 0.9, 0.225), ("9", 0.9, -0.225)):
        f.pad(num, x, y, 0.6, 0.25)
    for num, x in (("5", -0.25), ("6", 0.25)):
        f.pad(num, x, 0, 0.3, 2.4, CU_MASK)
        for y in (-0.63, 0.63):
            f.pad("", x, y, 0.28, 1.06, PASTE)
    f.rect("F.Fab", 0.1, -1.0, -1.0, 1.0, 1.0)
    f.line("F.Fab", 0.1, (-1.0, -0.5), (-0.5, -1.0))
    f.rect("F.CrtYd", 0.05, -1.45, -1.45, 1.45, 1.45)
    f.dot(-1.35, -1.15)
    return f, -2.3, 2.3


def drl0008a() -> tuple[Fp, float, float]:
    """TI DRL0008A, 4224486/G: ti-TPS629210-SLVSGE0B.pdf p.49: 8 pads 0.67 x 0.30, pitch 0.5, rows 1.48 apart."""
    f = Fp("TI_DRL0008A_SOT-5X3-8", "TI DRL0008A SOT-5X3 8, land from ti-TPS629210-SLVSGE0B.pdf p.49", "TPS629210 DRL SOT-583 buck")
    for i in range(4):
        f.pad(str(1 + i), -0.74, -0.75 + 0.5 * i, 0.67, 0.3)
        f.pad(str(8 - i), 0.74, -0.75 + 0.5 * i, 0.67, 0.3)
    f.rect("F.Fab", 0.1, -0.6, -1.05, 0.6, 1.05)
    f.line("F.Fab", 0.1, (-0.6, -0.75), (-0.3, -1.05))
    f.rect("F.CrtYd", 0.05, -1.35, -1.35, 1.35, 1.35)
    f.line("F.SilkS", 0.12, (-1.05, -1.17), (0.6, -1.17))
    f.line("F.SilkS", 0.12, (-0.6, 1.17), (0.6, 1.17))
    return f, -2.2, 2.2


def dqa0010a() -> tuple[Fp, float, float]:
    """TI DQA0010A, 4220328/A: ti-TPDxE05U06-SLVSBO7O.pdf p.29: 0.565 long, 0.20 wide (pads 3 and 8: 0.40), rows 0.835 apart."""
    f = Fp("TI_DQA0010A_USON-10_1x2.5mm", "TI DQA0010A USON 10, land from ti-TPDxE05U06-SLVSBO7O.pdf p.29", "TPD4E05U06 DQA ESD")
    for i in range(5):
        h = 0.4 if i == 2 else 0.2
        f.pad(str(1 + i), -0.4175, -1.0 + 0.5 * i, 0.565, h)
        f.pad(str(10 - i), 0.4175, -1.0 + 0.5 * i, 0.565, h)
    f.rect("F.Fab", 0.1, -0.5, -1.25, 0.5, 1.25)
    f.line("F.Fab", 0.1, (-0.5, -1.0), (-0.25, -1.25))
    f.rect("F.CrtYd", 0.05, -0.95, -1.5, 0.95, 1.5)
    f.dot(-0.95, -1.35)
    return f, -2.4, 2.4


def molex_54132() -> tuple[Fp, float, float]:
    """Molex 54132-4062: molex-54132-4062-SD-54132-064-revG.pdf p.2, N = 40. Tails at the top, tail entry at the bottom,
    circuit 1 at the left (p.1, "CKT. NO.1 MARK" in the top view)."""
    f = Fp("Molex_54132-4062_1x40_P0.5mm_BottomContact",
           "Molex 54132-4062, 40 circuits, bottom contact, land from molex-54132-4062-SD-54132-064-revG.pdf p.2; circuit 1 left, tail enters from below",
           "Molex 54132 FPC 0.5mm Easy-On")
    end = 0.5 * 39 / 2                       # 9.75: centre of the last circuit
    top = -2.25                              # upper edge of the 1.2 mm pads
    for i in range(40):
        f.pad(str(i + 1), -end + 0.5 * i, top + 0.6, 0.3, 1.2)
    sig = top + 1.2                          # lower edge of the signal pads
    y0 = sig + 0.9                           # upper edge of the nail pads
    for s in (-1, 1):
        a, b = end + 0.9, end + 3.3          # inner and outer edge
        pts = [(a, y0), (b - 0.8, y0), (b - 0.8, y0 + 0.8), (b, y0 + 0.8), (b, y0 + 2.4), (a, y0 + 2.4)]
        f.poly_pad("MP", [(s * x, y) for x, y in pts], (s * (a + 0.8), y0 + 1.2), '"F.Cu" "F.Paste" "F.Mask"')
        # DETAIL P: no pattern and no solder from 0.35 mm outside circuit 1 or 40 to the nail pad, 1.45 to 3.15 mm below the pads
        x1, x2 = sorted((s * (end + 0.35), s * a))
        f.keepout("Molex detail P: no copper", x1, sig + 1.45, x2, sig + 3.15)
    rear = sig - 0.3                         # housing rear edge, 0.3 above the lower pad edge
    f.rect("F.Fab", 0.1, -12.15, rear, 12.15, rear + 3.95)
    f.rect("F.Fab", 0.1, -12.75, rear + 3.95, 12.75, rear + 5.0)
    f.rect("Cmts.User", 0.1, -12.75, rear + 5.0, 12.75, rear + 6.55)
    f.text("Cmts.User", "actuator open, tail enters here", 0, rear + 5.8, 0.8)
    f.text("F.SilkS", "1", -end - 0.9, top + 0.5, 1.0)
    f.text("F.SilkS", "40", end + 1.1, top + 0.5, 1.0)
    f.line("F.SilkS", 0.12, (-13.0, rear + 5.12), (13.0, rear + 5.12))
    f.rect("F.CrtYd", 0.05, -13.3, top - 0.25, 13.3, rear + 6.8)
    return f, top - 1.3, rear + 8.0


def b3w_4150() -> tuple[Fp, float, float]:
    """Omron/Aratas B3W-4150: aratas-omron-B3W-A075-E1-08.pdf p.5, "PCB Processing Dimensions (top view)" and "Terminal
    Arrangement (top view)": five 1.2 mm holes, two 1.8 mm boss holes, 12.5 x 5, bosses 9 apart, terminal 5 at 6.9."""
    f = Fp("Omron_B3W-4150_12x12mm", "Omron/Aratas B3W-4150 with ground terminal, holes from aratas-omron-B3W-A075-E1-08.pdf p.5",
           "B3W tactile switch 12x12", smd=False)
    for num, x, y in (("4", -6.25, -2.5), ("3", 6.25, -2.5), ("2", -6.25, 2.5), ("1", 6.25, 2.5), ("5", 0, 6.9)):
        f.hole(num, x, y, 1.2, 2.0)
    for y in (-4.5, 4.5):
        f.hole("", 0, y, 1.8, 1.8)
    f.rect("F.Fab", 0.1, -6.0, -6.0, 6.0, 6.0)
    f.rect("F.Fab", 0.1, -1.9, -1.9, 1.9, 1.9)
    for y1, y2 in ((-6.12, -3.8), (-1.2, 1.2), (3.8, 6.12)):
        for x in (-6.12, 6.12):
            f.line("F.SilkS", 0.12, (x, y1), (x, y2))
    f.line("F.SilkS", 0.12, (-6.12, -6.12), (6.12, -6.12))
    f.line("F.SilkS", 0.12, (-6.12, 6.12), (-1.3, 6.12))
    f.line("F.SilkS", 0.12, (1.3, 6.12), (6.12, 6.12))
    f.rect("F.CrtYd", 0.05, -7.5, -6.45, 7.5, 8.15)
    return f, -7.3, 9.2


def dfe252012f() -> tuple[Fp, float, float]:
    """Murata DFE252012F: murata-DFE252012F-spec-JETE243A-0017D-01.pdf p.5: pads 2.0 high, 1.2 apart, 2.8 overall.
    p.7: no copper and no holes under the coil except its pads."""
    f = Fp("L_Murata_DFE252012F_2.5x2.0mm", "Murata DFE252012F, land from murata-DFE252012F-spec-JETE243A-0017D-01.pdf p.5", "inductor DFE252012F")
    for num, x in (("1", -1.0), ("2", 1.0)):
        f.pad(num, x, 0, 0.8, 2.0)
    f.keepout("Murata p.7: nothing under the coil", -0.6, -1.1, 0.6, 1.1)
    f.rect("F.Fab", 0.1, -1.25, -1.0, 1.25, 1.0)
    for y in (-1.22, 1.22):
        f.line("F.SilkS", 0.12, (-0.5, y), (0.5, y))
    f.rect("F.CrtYd", 0.05, -1.65, -1.35, 1.65, 1.35)
    return f, -2.2, 2.2


def murata_cap(size: str, l: float, w: float, a: float, b: float, c: float) -> tuple[Fp, float, float]:
    """Murata GCJ chips: "Land Dimensions", Table 1, reflow (murata-GCJ188R72A104KA01-02B.pdf p.26,
    murata-GCJ32ER71H475KA12-02B.pdf p.27). a = gap, b = pad length, c = pad width."""
    f = Fp(f"C_Murata_GCJ_{size}", f"Murata GCJ {size}, land a {a}, b {b}, c {c} mm from the GCJ sheets, Land Dimensions table", "capacitor GCJ soft termination")
    for num, s in (("1", -1), ("2", 1)):
        f.pad(num, s * (a + b) / 2, 0, b, c)
    f.rect("F.Fab", 0.1, -l / 2, -w / 2, l / 2, w / 2)
    ex, ey = a / 2 + b, max(w, c) / 2
    if a > 1:
        for y in (-ey - 0.15, ey + 0.15):
            f.line("F.SilkS", 0.12, (-a / 2 + 0.2, y), (a / 2 - 0.2, y))
    f.rect("F.CrtYd", 0.05, -ex - 0.25, -ey - 0.25, ex + 0.25, ey + 0.25)
    return f, -ey - 1.2, ey + 1.2


def apt1608() -> tuple[Fp, float, float]:
    """Kingbright APT1608: kingbright-APT1608SURCK-V22A.pdf p.1: pads 0.8 x 0.8, gap 0.85; pin 1 = cathode."""
    f = Fp("LED_Kingbright_APT1608_0603", "Kingbright APT1608, land from kingbright-APT1608SURCK-V22A.pdf p.1; pad 1 cathode", "LED 0603 APT1608")
    f.pad("1", -0.825, 0, 0.8, 0.8)
    f.pad("2", 0.825, 0, 0.8, 0.8)
    f.rect("F.Fab", 0.1, -0.8, -0.4, 0.8, 0.4)
    f.line("F.SilkS", 0.16, (-1.45, -0.55), (-1.45, 0.55))
    f.rect("F.CrtYd", 0.05, -1.6, -0.7, 1.5, 0.7)
    return f, -1.5, 1.5


def t1633() -> tuple[Fp, float, float]:
    """ADI (Maxim) T1633+4: land pattern 90-0031 rev C (analog.com, read 25 Dec 2026; adi-MAX98357A p.35 names it):
    pads 0.80 x 0.30, pitch 0.50, rows 2.85 apart, exposed pad 1.23 x 1.23. Pin order: adi-MAX98357A p.15."""
    f = Fp("ADI_T1633+4_TQFN-16_3x3mm_EP1.23mm", "ADI T1633+4 TQFN 16, 3 x 3 mm, land pattern 90-0031 rev C", "MAX98357A TQFN-16")
    for i in range(4):
        d = -0.75 + 0.5 * i
        f.pad(str(1 + i), -1.425, d, 0.8, 0.3)
        f.pad(str(5 + i), d, 1.425, 0.3, 0.8)
        f.pad(str(9 + i), 1.425, -d, 0.8, 0.3)
        f.pad(str(13 + i), -d, -1.425, 0.3, 0.8)
    f.pad("17", 0, 0, 1.23, 1.23, CU_MASK)
    for x in (-0.31, 0.31):                 # paste: four windows, 66 % of the pad
        for y in (-0.31, 0.31):
            f.pad("", x, y, 0.5, 0.5, PASTE)
    f.rect("F.Fab", 0.1, -1.5, -1.5, 1.5, 1.5)
    f.line("F.Fab", 0.1, (-1.5, -0.75), (-0.75, -1.5))
    for sx, sy in ((1, -1), (1, 1), (-1, 1)):
        f.line("F.SilkS", 0.12, (sx * 1.1, sy * 1.62), (sx * 1.62, sy * 1.62), (sx * 1.62, sy * 1.1))
    f.rect("F.CrtYd", 0.05, -2.1, -2.1, 2.1, 2.1)
    f.dot(-1.75, -1.2)
    return f, -3.0, 3.0


def sot23(name: str, desc: str, rows: float, length: float, width: float, body: tuple[float, float]) -> tuple[Fp, float, float]:
    """SOT-23 with pins 1 and 2 on the left (1 on top) and 3 on the right, as in KiCad."""
    f = Fp(name, desc, "SOT-23")
    for num, x, y in (("1", -rows / 2, -0.95), ("2", -rows / 2, 0.95), ("3", rows / 2, 0)):
        f.pad(num, x, y, length, width)
    w, h = body
    f.rect("F.Fab", 0.1, -w / 2, -h / 2, w / 2, h / 2)
    f.line("F.Fab", 0.1, (-w / 2, -h / 2 + 0.4), (-w / 2 + 0.4, -h / 2))
    for y in (-h / 2 - 0.12, h / 2 + 0.12):
        f.line("F.SilkS", 0.12, (-0.4, y), (w / 2, y))
    ex = rows / 2 + length / 2 + 0.25
    f.rect("F.CrtYd", 0.05, -ex, -h / 2 - 0.3, ex, h / 2 + 0.3)
    f.dot(-ex + 0.3, -0.95 - width / 2 - 0.3)
    return f, -h / 2 - 1.2, h / 2 + 1.2


def dbz0003a() -> tuple[Fp, float, float]:
    """TI DBZ0003A: ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf p.43: pads 1.3 x 0.6, rows 2.1 apart, pins 1 and 2 1.9 apart."""
    return sot23("TI_DBZ0003A_SOT-23-3", "TI DBZ0003A SOT-23, land from ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf p.43", 2.1, 1.3, 0.6, (1.3, 2.9))


def aos_sot23() -> tuple[Fp, float, float]:
    """AOS SOT23: aos-SOT23-PO-00001-revN.pdf p.1, recommended land pattern: pads 0.8 x 0.8, rows 2.40 apart, 0.95 off centre.
    Pins as in KiCad's SOT-23: 1 and 2 on the two-lead side, 3 alone. AOS draws G, S and D without numbers (aos-AO3400A p.1)."""
    return sot23("AOS_SOT23_PO-00001", "AOS SOT23, land from aos-SOT23-PO-00001-revN.pdf p.1", 2.4, 0.8, 0.8, (1.6, 2.9))


OWN = [rpw0010a, t1633, dbz0003a, aos_sot23, drl0008a, dqa0010a, molex_54132, b3w_4150, dfe252012f, apt1608,
       lambda: murata_cap("0603", 1.6, 0.8, 0.7, 0.7, 0.8), lambda: murata_cap("1206", 3.2, 1.6, 2.0, 1.15, 1.8),
       lambda: murata_cap("1210", 3.2, 2.5, 2.2, 1.1, 2.2)]


def tent_module(text: str) -> str:
    """KiCad opens the solder mask over the whole ground pad of the module, vias included. Espressif draws nine 0.9 mm squares
    (espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf p.45). Here: copper stays one square, mask opens only where paste goes,
    the vias are covered on both sides and have 0.3 mm holes in 0.7 mm pads (0.2 mm ring)."""
    for old, new, count in (('(size 0.6 0.6)\n\t\t(drill 0.2)\n\t\t(property pad_prop_heatsink)\n\t\t(layers "*.Cu" "F.Mask")',
                             '(size 0.7 0.7)\n\t\t(drill 0.3)\n\t\t(property pad_prop_heatsink)\n\t\t(layers "*.Cu")', 12),
                            ('(size 0.9 0.9)\n\t\t(layers "F.Paste")', '(size 0.9 0.9)\n\t\t(layers "F.Mask" "F.Paste")', 9),
                            ('(size 3.9 3.9)\n\t\t(property pad_prop_heatsink)\n\t\t(layers "F.Cu" "F.Mask")', '(size 3.9 3.9)\n\t\t(property pad_prop_heatsink)\n\t\t(layers "F.Cu")', 1)):
        if text.count(old) != count:
            raise ValueError(f"KiCad's module footprint has changed: {text.count(old)} times {old!r}, expected {count}")
        text = text.replace(old, new)
    return text


def build(pretty: Path = PRETTY) -> dict:
    if pretty.exists():
        shutil.rmtree(pretty)
    pretty.mkdir(parents=True)
    names = {"own": [], "stock": STOCK}
    for build in OWN:
        f, ry, vy = build()
        (pretty / f"{f.name}.kicad_mod").write_text(f.render(ry, vy), encoding="utf-8")
        names["own"].append(f.name)
    run(["kicad-cli", "fp", "upgrade", str(pretty)])
    for name, lib in STOCK.items():
        text = (STOCK_DIR / f"{lib}.pretty" / f"{name}.kicad_mod").read_text(encoding="utf-8")
        (pretty / f"{name}.kicad_mod").write_text(tent_module(text) if name.startswith("ESP32") else text, encoding="utf-8")
    return names


if __name__ == "__main__":
    print(json.dumps(build(), indent=1))
