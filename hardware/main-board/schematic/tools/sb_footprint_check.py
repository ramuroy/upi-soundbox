#!/usr/bin/env python3
"""Compares every footprint of the project with the maker's drawing.

    python3 tools/sb_footprint_check.py [folder.pretty]

Reads the finished .kicad_mod files with KiCad's own reader (pcbnew), measures them the way the drawing is dimensioned,
and compares with the numbers typed here from the drawing. It shares nothing with sb_footprints.py. Exits non-zero on
any difference. File names are in ../../datasheets/, pages are PDF pages.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pcbnew

HERE = Path(__file__).resolve().parent.parent
PRETTY = HERE / "kicad" / "soundbox.pretty"
MM = 1e6


class Meas:
    """Pads of one footprint, in mm. y grows downward, as on a drawing seen from the top."""

    def __init__(self, folder: Path, name: str):
        fp = pcbnew.PCB_IO_KICAD_SEXPR().FootprintLoad(str(folder), name)
        if fp is None:
            raise FileNotFoundError(name)
        self.cu: dict[str, list[tuple[float, float, float, float]]] = {}
        self.drill: dict[str, list[float]] = {}
        self.holes: list[tuple[float, float, float]] = []          # unplated: x, y, diameter
        self.paste: list[tuple[float, float, float, float]] = []
        self.mask: list[tuple[float, float, float, float]] = []      # openings in the top solder mask
        self.via_mask = 0                                            # plated holes with the mask open on either side
        self.keepouts: list[tuple[float, float, float, float]] = []
        for p in fp.Pads():
            b = p.GetBoundingBox()
            box = (b.GetLeft() / MM, b.GetTop() / MM, b.GetRight() / MM, b.GetBottom() / MM)
            if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                self.holes.append((p.GetPosition().x / MM, p.GetPosition().y / MM, p.GetDrillSize().x / MM))
                continue
            if p.IsOnLayer(pcbnew.F_Paste):
                self.paste.append(box)
            if p.IsOnLayer(pcbnew.F_Mask):
                self.mask.append(box)
            if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and (p.IsOnLayer(pcbnew.F_Mask) or p.IsOnLayer(pcbnew.B_Mask)):
                self.via_mask += 1
            if p.GetNumber() and p.IsOnLayer(pcbnew.F_Cu):
                self.cu.setdefault(p.GetNumber(), []).append(box)
                self.drill.setdefault(p.GetNumber(), []).append(p.GetDrillSize().x / MM)
        for z in fp.Zones():
            b = z.GetBoundingBox()
            self.keepouts.append((b.GetLeft() / MM, b.GetTop() / MM, b.GetRight() / MM, b.GetBottom() / MM))

    def box(self, n: str) -> tuple[float, float, float, float]:
        return max(self.cu[n], key=lambda b: (b[2] - b[0]) * (b[3] - b[1]))

    def x(self, n: str) -> float:
        return (self.box(n)[0] + self.box(n)[2]) / 2

    def y(self, n: str) -> float:
        return (self.box(n)[1] + self.box(n)[3]) / 2

    def w(self, n: str) -> float:
        return self.box(n)[2] - self.box(n)[0]

    def h(self, n: str) -> float:
        return self.box(n)[3] - self.box(n)[1]


Row = tuple[str, float, float, float, str]      # what, measured, maker's value (or the middle of a range), tolerance, source


def two_row(m: Meas, n: int, pitch: float, span: float, length: float, width: float, src: str, skip: tuple[int, ...] = ()) -> list[Row]:
    """Package with pins 1 to n/2 down the left side and the rest up the right side."""
    half = n // 2
    rows: list[Row] = [("rows, centre to centre", m.x(str(n)) - m.x("1"), span, 0.005, src)]
    for i in range(half):
        a, b = str(1 + i), str(n - i)
        want = (i - (half - 1) / 2) * pitch
        rows += [(f"pad {a} position down the side", m.y(a), want, 0.005, src), (f"pad {b} position down the side", m.y(b), want, 0.005, src),
                 (f"pad {a} left, pad {b} right", float(m.x(a) < 0 < m.x(b)), 1, 0, src)]
        for p in (a, b):
            rows.append((f"pad {p} length", m.w(p), length, 0.005, src))
            if int(p) not in skip:
                rows.append((f"pad {p} width", m.h(p), width, 0.005, src))
    return rows


def chip(m: Meas, gap: tuple[float, float], length: tuple[float, float], width: tuple[float, float], src: str) -> list[Row]:
    def rng(what: str, got: float, r: tuple[float, float]) -> Row:
        return (what, got, (r[0] + r[1]) / 2, (r[1] - r[0]) / 2 + 1e-6, src)
    return [rng("gap between the pads", m.box("2")[0] - m.box("1")[2], gap), rng("pad length", m.w("1"), length), rng("pad width", m.h("1"), width),
            ("both pads equal", m.w("1") - m.w("2") + m.h("1") - m.h("2"), 0, 0.001, src)]


def rpw(m: Meas) -> list[Row]:
    s = "ti-TPS2597-SLVSGG5D p.52"
    rows = [("pads 2 and 9, centre to centre", m.x("9") - m.x("2"), 1.8, 0.005, s), ("pads 5 and 6, centre to centre", m.x("6") - m.x("5"), 0.5, 0.005, s),
            ("pad 5 (IN) width", m.w("5"), 0.3, 0.005, s), ("pad 6 (OUT) width", m.w("6"), 0.3, 0.005, s),
            ("pad 5 length", m.h("5"), 2.4, 0.005, s), ("pad 6 length", m.h("6"), 2.4, 0.005, s),
            ("pad 5 left of pad 6 (p.4 figure 5-1)", float(m.x("5") < m.x("6")), 1, 0, s)]
    for n, y in (("2", -0.225), ("3", 0.225), ("8", 0.225), ("9", -0.225)):
        rows += [(f"pad {n} from the centre line", m.y(n), y, 0.005, s), (f"pad {n} length", m.w(n), 0.6, 0.005, s), (f"pad {n} width", m.h(n), 0.25, 0.005, s)]
    for n, sx, sy in (("1", -1, -1), ("4", -1, 1), ("7", 1, 1), ("10", 1, -1)):
        b = m.box(n)
        far_x, far_y = max(abs(b[0]), abs(b[2])), max(abs(b[1]), abs(b[3]))
        near_x, near_y = min(abs(b[0]), abs(b[2])), min(abs(b[1]), abs(b[3]))
        rows += [(f"pad {n} in its corner (p.4 figure 5-1)", float(m.x(n) * sx > 0 and m.y(n) * sy > 0), 1, 0, s),
                 (f"pad {n} length", far_x - near_x, 0.6, 0.005, s), (f"pad {n} height", far_y - near_y, 0.65, 0.005, s),
                 (f"pad {n} outer edge from the middle", far_x, 1.2, 0.005, s), (f"pad {n} end from the middle", far_y, 1.2, 0.005, s)]
    p = "ti-TPS2597-SLVSGG5D p.53"
    bars = [q for q in m.paste if abs((q[0] + q[2]) / 2) < 0.3]
    rows += [("paste windows on pads 5 and 6", len(bars), 4, 0, p), ("their width", bars[0][2] - bars[0][0], 0.28, 0.005, p),
             ("their length", bars[0][3] - bars[0][1], 1.06, 0.005, p)]
    return rows


def tqfn(m: Meas) -> list[Row]:
    s = "ADI land pattern 90-0031 rev C (T1633+4); pin order adi-MAX98357A p.15"
    rows = [("rows, left to right", m.x("9") - m.x("1"), 2.85, 0.005, s), ("rows, top to bottom", m.y("5") - m.y("16"), 2.85, 0.005, s),
            ("exposed pad width", m.w("17"), 1.23, 0.005, s), ("exposed pad height", m.h("17"), 1.23, 0.005, s)]
    for i in range(4):
        d = (i - 1.5) * 0.5
        for n, along, at, long, wide in ((1 + i, m.y, d, m.w, m.h), (5 + i, m.x, d, m.h, m.w), (9 + i, m.y, -d, m.w, m.h), (13 + i, m.x, -d, m.h, m.w)):
            q = str(n)
            rows += [(f"pad {q} position", along(q), at, 0.005, s), (f"pad {q} length", long(q), 0.8, 0.005, s), (f"pad {q} width", wide(q), 0.3, 0.005, s)]
    return rows


def molex(m: Meas) -> list[Row]:
    s = "molex-54132-4062-SD-54132-064-revG p.2"
    rows: list[Row] = [("circuit 1 left, 40 right, tails up (p.1 top view)", float(m.x("1") < m.x("40") and m.y("1") < m.y("MP")), 1, 0, s),
                       ("circuits 1 to 40", m.x("40") - m.x("1"), 19.5, 0.005, s)]
    rows += [(f"circuit {i} position", m.x(str(i)) - m.x("1"), 0.5 * (i - 1), 0.005, s) for i in range(2, 41)]
    rows += [("pad width", max(m.w(str(i)) for i in range(1, 41)), 0.3, 0.005, s), ("pad length", max(m.h(str(i)) for i in range(1, 41)), 1.2, 0.005, s)]
    nails = sorted(m.cu["MP"])
    low = m.box("1")[3]
    rows += [("fitting nail pads", len(nails), 2, 0, s), ("circuit 1 to left nail pad", m.x("1") - nails[0][2], 0.9, 0.005, s),
             ("circuit 40 to right nail pad", nails[1][0] - m.x("40"), 0.9, 0.005, s)]
    for n in nails:
        rows += [("nail pad width", n[2] - n[0], 2.4, 0.005, s), ("nail pad height", n[3] - n[1], 2.4, 0.005, s), ("signal pads to nail pad", n[1] - low, 0.9, 0.005, s)]
    for z in m.keepouts:
        rows += [("detail P area: start below the pads", z[1] - low, 1.45, 0.005, s), ("detail P area: end below the pads", z[3] - low, 3.15, 0.005, s),
                 ("detail P area: start beside circuit 1 or 40", min(abs(z[0]), abs(z[2])) - m.x("40"), 0.35, 0.005, s)]
    rows.append(("detail P areas", len(m.keepouts), 2, 0, s))
    return rows


def b3w(m: Meas) -> list[Row]:
    s = "aratas-omron-B3W-A075-E1-08 p.5 (top view)"
    rows: list[Row] = [("terminals side to side", m.x("3") - m.x("4"), 12.5, 0.005, s), ("terminals top to bottom", m.y("2") - m.y("4"), 5.0, 0.005, s),
                       ("terminal 5 below the centre", m.y("5"), 6.9, 0.005, s), ("terminal 5 on the centre line", m.x("5"), 0, 0.005, s),
                       ("4 upper left, 3 upper right", float(m.x("4") < 0 < m.x("3") and m.y("4") < 0 and m.y("3") < 0), 1, 0, s),
                       ("2 lower left, 1 lower right", float(m.x("2") < 0 < m.x("1") and m.y("2") > 0 and m.y("1") > 0), 1, 0, s)]
    rows += [(f"hole {n}", m.drill[n][0], 1.2, 0.005, s) for n in "12345"]
    ys = sorted(h[1] for h in m.holes)
    rows += [("boss holes", len(m.holes), 2, 0, s), ("boss hole size", m.holes[0][2], 1.8, 0.005, s), ("boss holes apart", ys[-1] - ys[0], 9.0, 0.005, s)]
    return rows


def dfe(m: Meas) -> list[Row]:
    s = "murata-DFE252012F-spec-JETE243A-0017D-01 p.5"
    return [("gap", m.box("2")[0] - m.box("1")[2], 1.2, 0.005, s), ("overall", m.box("2")[2] - m.box("1")[0], 2.8, 0.005, s),
            ("pad height", m.h("1"), 2.0, 0.005, s), ("pad height", m.h("2"), 2.0, 0.005, s), ("no-copper area under the coil (p.7)", len(m.keepouts), 1, 0, s)]


def led(m: Meas) -> list[Row]:
    s = "kingbright-APT1608SURCK-V22A p.1"
    return [("gap", m.box("2")[0] - m.box("1")[2], 0.85, 0.005, s), ("pad length", m.w("1"), 0.8, 0.005, s), ("pad width", m.h("1"), 0.8, 0.005, s),
            ("pad length", m.w("2"), 0.8, 0.005, s), ("pad width", m.h("2"), 0.8, 0.005, s)]


def esp(m: Meas) -> list[Row]:
    s = "espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8 p.45"
    rows: list[Row] = [("side rows apart", m.x("40") - m.x("1"), 17.5, 0.01, s), ("pad pitch", m.y("2") - m.y("1"), 1.27, 0.005, s),
                       ("side pad length", m.w("1"), 1.5, 0.005, s), ("side pad width", m.h("1"), 0.9, 0.005, s),
                       ("1 to 14 down the left side", m.y("14") - m.y("1"), 13 * 1.27, 0.01, s), ("15 to 26 along the bottom", m.x("26") - m.x("15"), 11 * 1.27, 0.01, s),
                       ("27 to 40 up the right side", m.y("27") - m.y("40"), 13 * 1.27, 0.01, s),
                       ("exposed pad from the left module edge", m.x("41") - (m.x("1") - 0.25), 7.5, 0.01, s),
                       ("exposed pad from the lower module edge", m.y("14") + 1.5 - m.y("41"), 10.29, 0.01, s),
                       ("bottom pads past the lower module edge", m.box("15")[3] - m.y("14") - 1.5, 0.5, 0.01, s),
                       # The drawing shows nine 0.9 mm squares, 3.7 overall; KiCad joins them into one ground pad of 3.9.
                       ("exposed pad overall (one pad in KiCad)", m.w("41"), 3.7, 0.21, s),
                       ("paste windows on the exposed pad", sum(1 for q in m.paste if m.box("41")[0] < q[0] and q[2] < m.box("41")[2]
                                                                and m.box("41")[1] < q[1] and q[3] < m.box("41")[3]), 9, 0, s)]
    inside = sorted(q for q in m.mask if m.box("41")[0] <= q[0] and q[2] <= m.box("41")[2] and m.box("41")[1] <= q[1] and q[3] <= m.box("41")[3])
    rows += [("mask windows on the exposed pad", len(inside), 9, 0, s), ("mask window size", max(q[2] - q[0] for q in inside), 0.9, 0.005, s),
             ("mask windows overall", inside[-1][2] - inside[0][0], 3.7, 0.01, s), ("mask window next to window", inside[3][0] - inside[0][2], 0.5, 0.01, s),
             ("vias under the module with open mask", m.via_mask, 0, 0, "solder must not run down the vias")]
    rows += [(f"pad {n} there", len(m.cu.get(str(n), [])) > 0, 1, 0, s) for n in range(1, 42)]
    return rows


def usb(m: Meas) -> list[Row]:
    s = "gct-USB4105-drawing-revB4 p.1"
    order = ["A5", "B7", "A6", "A7", "B6", "A8", "B5"]
    rows: list[Row] = [("CC1 to CC2 row: B8 A5 B7 A6 A7 B6 A8 B5, left to right",
                        float(all(m.x(a) < m.x(b) for a, b in zip(["B8", *order], order))), 1, 0, s)]
    for n, x in (("A1", -3.2), ("B12", -3.2), ("A4", -2.4), ("B9", -2.4), ("B8", -1.75), ("A5", -1.25), ("B7", -0.75), ("A6", -0.25), ("A7", 0.25), ("B6", 0.75),
                 ("A8", 1.25), ("B5", 1.75), ("A9", 2.4), ("B4", 2.4), ("A12", 3.2), ("B1", 3.2)):
        rows += [(f"contact {n} position", m.x(n), x, 0.005, s), (f"contact {n} width", m.w(n), 0.6 if abs(x) > 2 else 0.3, 0.005, s), (f"contact {n} length", m.h(n), 1.15, 0.005, s)]
    sh = sorted(m.cu["SH"])
    rows += [("shell slots", len(sh), 4, 0, s), ("shell slots apart, across", (sh[-1][0] + sh[-1][2] - sh[0][0] - sh[0][2]) / 2, 8.64, 0.005, s),
             ("shell slots apart, along", max((b[1] + b[3]) / 2 for b in sh) - min((b[1] + b[3]) / 2 for b in sh), 4.18, 0.005, s),
             ("locating holes", len(m.holes), 2, 0, s), ("locating hole size", m.holes[0][2], 0.65, 0.005, s),
             ("locating holes apart", abs(m.holes[1][0] - m.holes[0][0]), 5.78, 0.005, s)]
    return rows


def sot23(m: Meas, rows: float, length: float, width: float, s: str) -> list[Row]:
    out: list[Row] = [("rows, centre to centre", m.x("3") - m.x("1"), rows, 0.005, s), ("pads 1 and 2 apart", m.y("2") - m.y("1"), 1.9, 0.005, s),
                      ("pad 3 in the middle", m.y("3"), 0, 0.005, s), ("1 upper left, 2 lower left, 3 right", float(m.y("1") < 0 < m.y("2") and m.x("1") < 0 < m.x("3")), 1, 0, s)]
    for n in "123":
        out += [(f"pad {n} length", m.w(n), length, 0.005, s), (f"pad {n} width", m.h(n), width, 0.005, s)]
    return out


def jst(m: Meas) -> list[Row]:
    s = "jst-XH-catalog-eXH-2025-07 p.5"
    return [("pitch", m.x("2") - m.x("1"), 2.5, 0.005, s), ("hole 1", m.drill["1"][0], 1.0, 0.1, s), ("hole 2", m.drill["2"][0], 1.0, 0.1, s)]


def pad_dia(d: float):
    return lambda m: [("diameter", m.w("1"), d, 0.005, "architecture.md section 5: labelled round pads")]


def koa(m: Meas, l: float, w: float, s: str) -> list[Row]:
    """KOA publishes no land pattern in the files of the library. Checked instead: the pads reach past the part on every side."""
    return [("pads longer than the part, each end 0.15 mm or more", float((m.box("2")[2] - m.box("1")[0] - l) / 2 >= 0.15), 1, 0, s),
            ("pads at least as wide as the part", float(m.h("1") >= w), 1, 0, s), ("gap", m.box("2")[0] - m.box("1")[2], l / 2, l / 8 + 0.05, s)]


GCJ = "murata GCJ sheets, Land Dimensions, reflow (GCJ188 p.26, GCJ31 and GCJ32 p.27)"
CHECKS = {
    "TI_RPW0010A_VQFN-HR-10_2x2mm": rpw,
    "ADI_T1633+4_TQFN-16_3x3mm_EP1.23mm": tqfn,
    "TI_DRL0008A_SOT-5X3-8": lambda m: two_row(m, 8, 0.5, 1.48, 0.67, 0.3, "ti-TPS629210-SLVSGE0B p.49"),
    "TI_DQA0010A_USON-10_1x2.5mm": lambda m: two_row(m, 10, 0.5, 0.835, 0.565, 0.2, "ti-TPDxE05U06-SLVSBO7O p.29", skip=(3, 8))
    + [(f"pad {n} width", m.h(n), 0.4, 0.005, "ti-TPDxE05U06-SLVSBO7O p.29") for n in ("3", "8")],
    "Molex_54132-4062_1x40_P0.5mm_BottomContact": molex,
    "Omron_B3W-4150_12x12mm": b3w,
    "L_Murata_DFE252012F_2.5x2.0mm": dfe,
    "LED_Kingbright_APT1608_0603": led,
    "C_Murata_GCJ_0603": lambda m: chip(m, (0.6, 0.9), (0.6, 0.8), (0.6, 1.0), GCJ),
    "C_Murata_GCJ_1206": lambda m: chip(m, (1.9, 2.1), (1.0, 1.3), (1.7, 1.9), GCJ),
    "C_Murata_GCJ_1210": lambda m: chip(m, (2.0, 2.4), (1.0, 1.2), (1.8, 2.3), GCJ),
    "ESP32-S3-WROOM-1": esp,
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": usb,
    "TI_DBZ0003A_SOT-23-3": lambda m: sot23(m, 2.1, 1.3, 0.6, "ti-TLV803E-TLV809E-TLV810E-SLVSES2J p.43"),
    "AOS_SOT23_PO-00001": lambda m: sot23(m, 2.4, 0.8, 0.8, "aos-SOT23-PO-00001-revN p.1"),
    "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical": jst,
    "R_0603_1608Metric": lambda m: koa(m, 1.6, 0.8, "koa-RK73-RT p.1, susumu-RG p.1: body 1.6 x 0.8"),
    "R_1206_3216Metric": lambda m: koa(m, 3.2, 1.6, "koa-RK73H p.1, koa-SG73P p.1: body 3.2 x 1.6"),
    "TestPoint_Pad_D1.0mm": pad_dia(1.0),
    "TestPoint_Pad_D1.5mm": pad_dia(1.5),
}


def check(folder: Path = PRETTY) -> tuple[list[str], list[tuple[str, Row, bool]]]:
    failures, table = [], []
    have = {p.stem for p in folder.glob("*.kicad_mod")}
    for name in sorted(have ^ set(CHECKS)):
        failures.append(f"footprint {name}: {'not checked' if name in have else 'missing'}")
    for name, fn in CHECKS.items():
        if name not in have:
            continue
        try:
            rows = fn(Meas(folder, name))
        except (KeyError, IndexError) as e:
            failures.append(f"footprint {name}: pad {e} missing")
            continue
        for row in rows:
            ok = abs(row[1] - row[2]) <= row[3] + 1e-9
            table.append((name, row, ok))
            if not ok:
                failures.append(f"footprint {name}: {row[0]} is {row[1]:.3f}, maker {row[2]:.3f} ({row[4]})")
    return failures, table


def report(table: list[tuple[str, Row, bool]]) -> str:
    out = ["# Footprints against the makers' drawings", "",
           "Written by `tools/sb_footprint_check.py`, which measures the finished footprint files. Dimensions in mm. Rows that ask",
           "a yes/no question show 1 for yes. File names are in `../../datasheets/`, pages are PDF pages.", ""]
    names = list(dict.fromkeys(t[0] for t in table))
    for n in names:
        rows = [t for t in table if t[0] == n]
        out += [f"## {n}", "", f"Source: {', '.join(dict.fromkeys(r[1][4] for r in rows))}. {len(rows)} dimensions, "
                f"{sum(not r[2] for r in rows)} differ.", "", "| Dimension | Footprint | Maker | Allowed ± | |", "|---|---|---|---|---|"]
        out += [f"| {r[0]} | {r[1]:.3f} | {r[2]:.3f} | {r[3]:.3f} | {'ok' if ok else '**differs**'} |" for _, r, ok in rows]
        out.append("")
    return "\n".join(out)


if __name__ == "__main__":
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else PRETTY
    bad, tab = check(folder)
    if folder == PRETTY:
        (HERE / "output").mkdir(exist_ok=True)
        (HERE / "output" / "footprint-check.md").write_text(report(tab), encoding="utf-8")
    print(f"{len(tab)} dimensions in {len(CHECKS)} footprints, {len(bad)} failures")
    print("\n".join(bad))
    sys.exit(bool(bad))
