#!/usr/bin/env python3
"""Draws the floor plan from the built board: front, side and back at 1:1 on A3, and the tail and height detail at 3:1.

    python3 tools/lay_draw.py        writes ../drawings/floorplan.pdf, .svg and .png
"""

from __future__ import annotations

import math
import subprocess
import tempfile
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
matplotlib.rcParams.update({"svg.hashsalt": "soundbox", "pdf.fonttype": 42, "font.family": "DejaVu Sans", "path.simplify": False})
import matplotlib.pyplot as plt                                      # noqa: E402
from matplotlib.patches import Circle, Polygon, Rectangle       # noqa: E402

import lay_data as D                                                 # noqa: E402
from lay_check import Checker                                        # noqa: E402

PW, PH = 420.0, 297.0
COLOURS = {"usb": "#9ecae1", "input": "#fdae6b", "efuse": "#fdae6b", "buck": "#fdd0a2", "module": "#a1d99b", "display": "#bcbddc", "backlight": "#bcbddc",
           "audio": "#fa9fb5", "keypad": "#d9d9d9", "led": "#d9d9d9", "fixture": "#ffe08a", "pads": "#ffe08a"}
CASE, GREY, DIM = "#7a4b1e", "#666666", "#1f4e9c"


class Sheet:
    def __init__(self) -> None:
        self.fig = plt.figure(figsize=(PW / 25.4, PH / 25.4))

    def view(self, x: float, y: float, w: float, h: float, x0: float, y0: float, scale: float = 1.0, mirror: bool = False):
        """Axes at paper position x, y (mm, from the upper left corner). x0, y0: drawing coordinate at that corner."""
        ax = self.fig.add_axes((x / PW, 1 - (y + h) / PH, w / PW, h / PH))
        ax.set_xlim((x0 + w / scale, x0) if mirror else (x0, x0 + w / scale))
        ax.set_ylim(y0 + h / scale, y0)
        ax.axis("off")
        return ax

    def note(self, x: float, y: float, s: str, size: float = 7, **kw) -> None:
        self.fig.text(x / PW, 1 - y / PH, s, fontsize=size, va="top", **kw)


def rect(ax, b, **kw):
    ax.add_patch(Rectangle((b[0], b[1]), b[2] - b[0], b[3] - b[1], **{"fill": False, "lw": 0.5, "ec": "black", **kw}))


def dim(ax, a, b, at: float, s: str, vertical: bool = True, size: float = 5.5, side: int = -1) -> None:
    """Dimension line between a and b. vertical: a, b are y values and the line stands at x = at."""
    p, q = ((at, a), (at, b)) if vertical else ((a, at), (b, at))
    ax.annotate("", p, q, arrowprops={"arrowstyle": "<->", "lw": 0.45, "color": DIM, "shrinkA": 0, "shrinkB": 0, "mutation_scale": 5})
    if vertical:
        ax.text(at + side * 0.8, (a + b) / 2, s, rotation=90, ha="right" if side < 0 else "left", va="center", fontsize=size, color=DIM)
    else:
        ax.text((a + b) / 2, at - 0.6, s, ha="center", va="bottom", fontsize=size, color=DIM)


def ext(ax, pts) -> None:
    ax.plot([p[0] for p in pts], [p[1] for p in pts], lw=0.25, color=DIM)


def outline(ax, **kw) -> None:
    ax.add_patch(Polygon(D.OUTLINE, closed=True, **{"fc": "#f4f8f2", "ec": "black", "lw": 1.0, **kw}))


def main() -> None:
    c = Checker(drc=False)
    places, parts = c.places, c.parts
    s = Sheet()
    shapes = D.display(c.at("J2"))
    panel, tail, wide, active = shapes["panel"], shapes["tail"], shapes["wide"], shapes["active"]
    ant = D.antenna(c.at("U1"))
    plug = D.plug(c.at("J1"))
    spk = D.speaker()
    top = 52.0                                                       # paper y of the board's upper edge

    # ------------------------------------------------ front
    ax = s.view(10, top - 27, 135, 218, -28, -27)
    outline(ax)
    a = D.ANT_FREE
    rect(ax, (ant[0] - a, ant[1] - a, ant[2] + a, ant[3] + a), ec="#c0392b", ls="--", lw=0.6, fc="#fdecea", fill=True, zorder=0)
    rect(ax, ant, fc="#c0392b", fill=True, alpha=0.75, lw=0.4)
    rect(ax, (plug[0], -12, plug[2], plug[3]), fc="#eeeeee", fill=True, ls="--", lw=0.5)
    ax.text((plug[0] + plug[2]) / 2, -6, "cable\nplug", ha="center", va="center", fontsize=5)
    ax.text((ant[0] + ant[2]) / 2, (ant[1] + ant[3]) / 2, "ANTENNA", ha="center", va="center", fontsize=5.5, color="white")
    ax.text(ant[2] + a - 0.5, ant[1] - a + 0.6, "15 mm: no metal", ha="right", va="top", fontsize=5.5, color="#c0392b")
    rect(ax, tail, fc="#f3d9a4", fill=True, lw=0.4)
    rect(ax, wide, fc="#f3d9a4", fill=True, lw=0.4)
    rect(ax, panel, fc="#e8edf2", fill=True, lw=0.9)
    rect(ax, active, fc="#cfe0ee", fill=True, lw=0.4)
    ax.text(28, 74, "DS1 display\nturned by 180°, tail up", ha="center", va="center", fontsize=8)
    ax.text(28, 26, "tail", ha="center", va="center", fontsize=6)
    for r, f in c.fps.items():
        if r not in places or f.IsFlipped():
            continue
        b = c.body(r)
        rect(ax, b, fc=COLOURS[places[r].block], fill=True, lw=0.35)
        w, h = b[2] - b[0], b[3] - b[1]
        if r.startswith("SW"):
            x, y = c.at(r)
            k = D.KEY_CAP / 2
            rect(ax, (x - k, y - k, x + k, y + k), fc="white", fill=True, lw=0.7)
            ax.text(x, y, r, ha="center", va="center", fontsize=6)
        elif min(w, h) >= 2.4 or r in ("J2",):
            ax.text((b[0] + b[2]) / 2, (b[1] + b[3]) / 2, r, ha="center", va="center", fontsize=6 if min(w, h) > 5 else 4, rotation=0 if w >= h * 0.7 else 90)
    for n, (x, y) in D.SCREWS.items():
        ax.add_patch(Circle((x, y), D.SCREW_FREE / 2, fill=False, lw=0.4, ec=CASE, ls="--"))
        ax.add_patch(Circle((x, y), D.SCREW_D / 2, fc="white", ec="black", lw=0.6))
        ax.text(x, y, n, ha="center", va="center", fontsize=4)
    for x, y in D.POSTS:
        ax.add_patch(Circle((x, y), D.POST_D / 2, fill=False, lw=0.4, ec=CASE, ls=":"))
    for x, y, _ in D.FIDUCIALS.values():
        ax.add_patch(Circle((x, y), 0.5, fc="black", lw=0))
    for t, xy, at in (("USB input, ESD,\ndamping", (55.5, 13.5), (62, -5)), ("eFuse U2", (64.8, 31), (69.5, 36.6)), ("3.3 V converter U3", (68, 41), (66.2, 47.0)),
                      ("amplifier U5", (74.5, 58), (57.5, 66)), ("key ESD and\nseries resistors", (70, 95.5), (57.5, 86)),
                      ("backlight\nR61-R64, Q1", (5.7, 24.6), (4.6, 33.2))):
        ax.annotate(t, xy, at, fontsize=5, va="center", arrowprops={"arrowstyle": "-", "lw": 0.35, "color": GREY})
    # dimensions
    W, H = D.W, D.H
    dim(ax, 0, W, 184.5, f"{W:g}", vertical=False)
    ext(ax, [(0, H), (0, 185)])
    ext(ax, [(W, H), (W, 185)])
    dim(ax, 0, H, -20, f"{H:g}")
    ext(ax, [(0, 0), (-20.5, 0)])
    ext(ax, [(0, H), (-20.5, H)])
    dim(ax, panel[1], panel[3], -7, f"{D.DISP_L:g} ±0.2")
    dim(ax, 0, panel[1], -7, f"{panel[1]:.1f}")
    dim(ax, D.KEY_ROWS[0], D.KEY_ROWS[1], -7, f"{D.PITCH:g}")
    dim(ax, D.KEY_ROWS[1], D.KEY_ROWS[2], -7, f"{D.PITCH:g}")
    dim(ax, D.KEY_ROWS[2], D.KEY_ROWS[3], -7, f"{D.PITCH:g}")
    dim(ax, 0, D.KEY_ROWS[0], -13, f"{D.KEY_ROWS[0]:g}")
    for y in (panel[1], panel[3], *D.KEY_ROWS):
        ext(ax, [(-7.4, y), (3 if y in (panel[1], panel[3]) else 11.5, y)])
    ext(ax, [(-13.4, D.KEY_ROWS[0]), (-7, D.KEY_ROWS[0])])
    for x0, x1 in zip((0, *D.KEY_COLS), (*D.KEY_COLS, W)):
        dim(ax, x0, x1, 180.8, f"{x1 - x0:g}", vertical=False, size=5)
    for x in D.KEY_COLS:
        ext(ax, [(x, 175), (x, 181.2)])
    dim(ax, D.CUT_X, W, -20.5, f"{W - D.CUT_X:g}", vertical=False)
    ext(ax, [(D.CUT_X, 6), (D.CUT_X, -21)])
    ext(ax, [(W, 6), (W, -21)])
    dim(ax, D.CUT_X, ant[0], 3.6, f"{ant[0] - D.CUT_X:.1f}", vertical=False, size=4.8)
    dim(ax, 0, c.at("J1")[0], -14, f"{c.at('J1')[0]:g}", vertical=False)
    ext(ax, [(c.at("J1")[0], -14.4), (c.at("J1")[0], -12)])
    ext(ax, [(0, -14.4), (0, 0)])
    dim(ax, 0, c.at("J2")[0], -3.0, f"{c.at('J2')[0]:g}", vertical=False)
    ext(ax, [(c.at("J2")[0], -3.4), (c.at("J2")[0], 7)])
    dim(ax, 0, D.CUT_Y, 92.8, f"{D.CUT_Y:g}", side=1)
    ext(ax, [(55, 0), (93.2, 0)])
    dim(ax, 0, D.SCREWS["H2"][1], 97.0, f"{D.SCREWS['H2'][1]:g}", side=1)
    ext(ax, [(85, 42), (97.4, 42)])
    ext(ax, [(93, 0), (97.4, 0)])
    dim(ax, D.SCREWS["H4"][1], D.SCREWS["H6"][1], 93.0, f"{D.SCREWS['H6'][1] - D.SCREWS['H4'][1]:g}", side=1)
    ext(ax, [(85, 109.5), (93.4, 109.5)])
    ext(ax, [(85, 173), (97.4, 173)])
    dim(ax, D.SCREWS["H6"][1], H, 97.0, f"{H - D.SCREWS['H6'][1]:g}", side=1)
    ext(ax, [(90, H), (97.4, H)])
    s.note(38, 14, "Front, 1:1", 10, weight="bold")

    # ------------------------------------------------ side, seen from the left edge of the board; paper x = height
    # height z over the board surface: front to the right
    zx = 196.0                                                       # paper x of the board surface
    ax = s.view(148, top - 27, 66, 218, -(zx - 148), -27)
    T = D.THICKNESS
    rect(ax, (-T, 0, 0, H), fc="#8fbc8f", fill=True, lw=0.5)
    fi, fo = D.FRONT_IN, D.FRONT_OUT
    keyhole = [(y - D.KEY_CUT / 2, y + D.KEY_CUT / 2) for y in D.KEY_ROWS]
    window = (active[1] - 0.8, active[3] + 0.8)
    y = -3.5
    for o in [window, *keyhole]:
        rect(ax, (fi, y, fo, o[0]), fc="#e6d3bd", fill=True, ec=CASE, lw=0.5)
        y = o[1]
    rect(ax, (fi, y, fo, H + 3.5), fc="#e6d3bd", fill=True, ec=CASE, lw=0.5)
    for ky in D.KEY_ROWS:
        rect(ax, (0, ky - 6, 4.3, ky + 6), fc="#d9d9d9", fill=True, lw=0.4)
        rect(ax, (4.5, ky - D.KEY_CAP / 2, D.KEY_TOP, ky + D.KEY_CAP / 2), fc="white", fill=True, lw=0.6)
        for d in (-6.9, -2.5, 2.5):
            rect(ax, (-D.SW_PINS, ky + d - 0.4, -T, ky + d + 0.4), fc="#999999", fill=True, lw=0.2)
    db = D.DISP_BACK
    rect(ax, (db, panel[1], db + D.DISP_T, panel[3]), fc="#cfe0ee", fill=True, lw=0.7)
    jy = c.at("J2")[1]
    rect(ax, (0, jy + D.J2_REAR, 2.0, jy + D.J2_REAR + 5), fc=COLOURS["display"], fill=True, lw=0.4)
    ys = [panel[1] - k * 0.5 for k in range(int((panel[1] - jy - D.J2_REAR - 4.6) / 0.5) + 1)]
    n = len(ys) - 1
    z0, z1 = db + D.TAIL_EXIT, D.J2_SLOT
    ax.plot([z1 + (z0 - z1) * (1 + math.cos(math.pi * i / n)) / 2 for i in range(n + 1)], ys, color="#c98a1b", lw=1.0)
    uy = c.at("U1")[1]
    rect(ax, (0, uy - 12.75, 0.8, uy + 12.75), fc=COLOURS["module"], fill=True, lw=0.4)
    rect(ax, (0.8, uy - 5.9, D.MODULE_T, uy + 11.7), fc=COLOURS["module"], fill=True, lw=0.4)
    rect(ax, (0, 0, 3.31, 7.35), fc=COLOURS["usb"], fill=True, lw=0.4)
    j3 = c.body("J3")
    rect(ax, (-T - D.J3_MATED, j3[1], -T, j3[3]), fc=COLOURS["audio"], fill=True, lw=0.5)
    ax.text(-T - 2.5, (j3[1] + j3[3]) / 2, "J3", ha="center", va="center", fontsize=5)
    zb = -T - D.SPK_GAP
    zf = zb - D.SPK_DEPTH
    cy = D.SPK_AT[1]
    ax.add_patch(Polygon([(zb, cy - 30), (zb, cy + 30), (zf + 4, cy + 31), (zf + 4, spk[3]), (zf, spk[3]), (zf, spk[1]), (zf + 4, spk[1]), (zf + 4, cy - 31)],
                         closed=True, fc="#dddddd", ec="black", lw=0.6, alpha=0.9))
    ax.text((zb + zf) / 2, cy + 16, "LS1 speaker", rotation=90, ha="center", va="center", fontsize=7)
    zc = zf - 2.5
    for y0, y1 in ((-3.5, cy - D.SPK_CUT / 2), (cy + D.SPK_CUT / 2, H + 3.5)):
        rect(ax, (zc, y0, zf, y1), fc="#e6d3bd", fill=True, ec=CASE, lw=0.5)
    for y in sorted({p[1] for p in D.POSTS}):
        rect(ax, (zf, y - 3, -T, y + 3), fc="#efe3d3", fill=True, ec=CASE, lw=0.4, ls=":")
    for q in ("H1", "H3", "H5"):
        y = D.SCREWS[q][1]
        rect(ax, (zf, y - 3, -T, y + 3), fc="#efe3d3", fill=True, ec=CASE, lw=0.4)
    ax.text(-26, 141, "case posts under the keypad", rotation=90, ha="center", va="center", fontsize=5, color=CASE)
    dim(ax, zc, fo, -10, f"about {fo - zc:.0f}", vertical=False)
    dim(ax, zf, zb, 186.0, f"{D.SPK_DEPTH:g}", vertical=False)
    dim(ax, zb, -T, 186.0, f"{D.SPK_GAP:g}", vertical=False, size=5)
    dim(ax, 0, D.KEY_TOP, 186.0, f"{D.KEY_TOP:g}", vertical=False, size=5)
    ext(ax, [(zf, 104), (zf, 186.5)])
    ext(ax, [(zb, 101), (zb, 186.5)])
    ext(ax, [(0, H), (0, 186.5)])
    ext(ax, [(D.KEY_TOP, 174), (D.KEY_TOP, 186.5)])
    s.note(150, 14, "Side, from the left, 1:1\nBrown: case, a proposal", 10, weight="bold")

    # ------------------------------------------------ back
    ax = s.view(228, top - 27, 102, 218, -6, -27, mirror=True)
    outline(ax)
    rect(ax, ant, fc="#c0392b", fill=True, alpha=0.75, lw=0.4)
    rect(ax, spk, ec=CASE, ls="--", lw=0.8)
    ax.add_patch(Circle(D.SPK_AT, D.SPK_BASKET / 2, fill=False, ec=CASE, lw=0.6, ls="--"))
    d = D.SPK_HOLES / 2 / math.sqrt(2)
    for i in (-1, 1):
        for j in (-1, 1):
            ax.add_patch(Circle((D.SPK_AT[0] + i * d, D.SPK_AT[1] + j * d), 2.25, fill=False, ec=CASE, lw=0.5))
    ax.text(D.SPK_AT[0], D.SPK_AT[1], f"LS1 behind the board\n{D.SPK_FRAME:g} x {D.SPK_FRAME:g} x {D.SPK_DEPTH:g}\nopening {D.SPK_CUT:g}, holes on {D.SPK_HOLES:g}",
            ha="center", va="center", fontsize=6.5, color=CASE)
    rect(ax, j3, fc=COLOURS["audio"], fill=True, lw=0.6)
    ax.text((j3[0] + j3[2]) / 2, (j3[1] + j3[3]) / 2, "J3", ha="center", va="center", fontsize=6)
    for r in c.fps:
        if r.startswith("TP"):
            x, y = c.at(r)
            big = places[r].block == "fixture"
            ax.add_patch(Circle((x, y), 0.75 if big else 0.5, fc="#e0a800", ec="black", lw=0.3))
    row = [c.at(r) for r in places if places[r].block == "fixture" and r in c.fps]
    x0, x1 = min(p[0] for p in row), max(p[0] for p in row)
    rect(ax, (x0 - 1.6, row[0][1] - 1.6, x1 + 1.6, row[0][1] + 1.6), ec="#9a7400", lw=0.6)
    ax.annotate("programming row, 2.54 mm grid:\n" + ", ".join(D.PAD_TEXT.get(q, q) for q in reversed(D.FIXTURE_NETS)), (x0 - 1.6, row[0][1]), (61, -11), fontsize=5, ha="center",
                va="center", arrowprops={"arrowstyle": "-", "lw": 0.35, "color": GREY})
    for r, f in c.fps.items():
        if r.startswith("SW"):
            for q in f.Pads():
                x, y = q.GetPosition().x / 1e6 - D.PAGE[0], q.GetPosition().y / 1e6 - D.PAGE[1]
                ax.add_patch(Circle((x, y), q.GetSize().x / 2e6, fc="white" if not q.GetNumber() else "#c9c9c9", ec="black", lw=0.3))
    for x, y in D.POSTS:
        ax.add_patch(Circle((x, y), D.POST_D / 2, fc="#efe3d3", ec=CASE, lw=0.7))
        ax.text(x, y, "post", ha="center", va="center", fontsize=4.5, color=CASE)
    for q, (x, y) in D.SCREWS.items():
        ax.add_patch(Circle((x, y), D.SCREW_FREE / 2, fill=False, lw=0.4, ec=CASE, ls="--"))
        ax.add_patch(Circle((x, y), D.SCREW_D / 2, fc="white", ec="black", lw=0.6))
        ax.text(x, y, q, ha="center", va="center", fontsize=4)
    dim(ax, D.POSTS[0][0], D.POSTS[1][0], 180.8, f"{D.PITCH:g}", vertical=False)
    dim(ax, D.POSTS[1][0], D.POSTS[2][0], 180.8, f"{D.PITCH:g}", vertical=False)
    dim(ax, 0, D.POSTS[0][0], 180.8, f"{D.POSTS[0][0]:g}", vertical=False)
    for x in (0, 27, 45, 63):
        ext(ax, [(x, 160 if x else H), (x, 181.2)])
    dim(ax, 0, D.SCREWS["H1"][0], -3, f"{D.SCREWS['H1'][0]:g}", vertical=False)
    ext(ax, [(0, 0), (0, -3.4)])
    ext(ax, [(5, 2), (5, -3.4)])
    s.note(236, 14, "Back, 1:1\nGold: 40 test pads", 10, weight="bold")

    # ------------------------------------------------ tail and heights, 3:1
    S = 3.0
    ax = s.view(30, 243, 300, 48, -5, -13.0, S)                      # x: way along the board from the upper edge, y: minus the height
    rect(ax, (0, 0, 92, T), fc="#8fbc8f", fill=True, lw=0.5)
    rect(ax, (-4, -fo, active[1] - 0.8, -fi), fc="#e6d3bd", fill=True, ec=CASE, lw=0.5)
    pocket = (wide[1] - 2.0, wide[3] + 2.0)
    rect(ax, (pocket[0], -fi - 1.0, pocket[1], -fi), fc="white", fill=True, ec=CASE, lw=0.5)
    ax.text((pocket[0] + pocket[1]) / 2, -fo + 0.45, "pocket 1 mm deep over the parts on the tail", ha="center", va="center", fontsize=5.5, color=CASE)
    rect(ax, (0, -3.31, 7.35, 0), fc=COLOURS["usb"], fill=True, lw=0.4, alpha=0.35, ls="--")
    ax.text(1.0, -4.0, "J1 3.31", fontsize=5.5)
    rect(ax, (jy + D.J2_REAR, -2.0, jy + D.J2_REAR + 5, 0), fc=COLOURS["display"], fill=True, lw=0.5)
    ax.text(jy + D.J2_REAR + 2.5, -0.35, "J2, 2.0 high", ha="center", va="center", fontsize=5.5)
    rect(ax, (panel[1], -db - D.DISP_T, 92, -db), fc="#cfe0ee", fill=True, lw=0.7)
    rect(ax, (panel[1], -fi, active[1] - 0.8, -fi + D.GASKET), fc="#444444", fill=True, lw=0.2)
    ax.text(64, -db - 1.2, "DS1, 2.39 ±0.2", ha="center", va="center", fontsize=6.5)
    ax.plot(ys, [-(z1 + (z0 - z1) * (1 + math.cos(math.pi * i / n)) / 2) for i in range(n + 1)], color="#c98a1b", lw=1.6)
    zt = lambda q: z1 + (z0 - z1) * (1 + math.cos(math.pi * min(max((panel[1] - q) / (panel[1] - ys[-1]), 0), 1))) / 2          # noqa: E731
    ax.add_patch(Polygon([(wide[1], -zt(wide[1])), (wide[3], -zt(wide[3])), (wide[3], -zt(wide[3]) - D.TAIL_PARTS), (wide[1], -zt(wide[1]) - D.TAIL_PARTS)], closed=True, fill=False,
                         ls="--", lw=0.5, ec="#c98a1b"))
    ax.text(18.2, -5.2, "parts on the tail,\nup to 1.5 high", fontsize=5.5, ha="right", va="center", color="#8a5d0c")
    dim(ax, 0, -db, 56, f"{db:.1f}", side=1)
    dim(ax, 0, -fi, 88, f"{fi:g}", side=1)
    dim(ax, 0, -fo, 90.6, f"{fo:g}", side=1)
    dim(ax, 0, T, 93, f"{T:g}", side=1)
    end = tail[1]
    dim(ax, end, panel[1], 2.9, f"{D.TAIL_SPAN:g} along the board; the tail is {D.TAIL_L:g} ±0.5 long", vertical=False)
    s.note(30, 239, "Tail and heights, 3:1. Heights are over the front of the board", 9, weight="bold")

    # ------------------------------------------------ text
    x = 341
    s.note(x, 14, "UPI soundbox main board\nFloor plan, draft A", 12, weight="bold")
    s.note(x, 32, "All sizes in mm. Drawn from the board file by\nlayout/tools/lay_draw.py. Print without scaling.", 6.5)
    lines = [("Board", f"{D.W:g} x {D.H:g} x {D.THICKNESS:g}, 4 layers, corners R{D.CORNER:g}"), ("Cut-out", f"{D.W - D.CUT_X:g} x {D.CUT_Y:g} for the antenna, inner corner R{D.CUT_R:g}"),
             ("Screws", f"6 x M3, hole {D.SCREW_D:g}, free circle {D.SCREW_FREE:g}"), ("Posts", f"9 places, {D.POST_D:g} wide, plastic"),
             ("Key openings", f"{D.KEY_CUT:g} +0.05/0 square"), ("Keys", "case must not touch the key tops"),
             ("Case front", f"outer face {D.FRONT_OUT - 0.5:g} to {D.FRONT_OUT + 0.5:g} over the board")]
    y = 46.0
    for k, v in lines:
        s.note(x, y, k, 6.5, weight="bold")
        s.note(x + 20, y, v, 6)
        y += 6
    s.note(x, y + 4, "Colours", 7, weight="bold")
    y += 9
    for k, name in (("usb", "USB socket and its ESD array"), ("efuse", "power input, eFuse"), ("buck", "3.3 V converter"), ("module", "module, reset, sensing"),
                    ("display", "display connector, backlight"), ("audio", "amplifier, speaker connector"), ("keypad", "keys, power LED")):
        s.fig.add_artist(Rectangle((x / PW, 1 - (y + 3.2) / PH), 5 / PW, 3.2 / PH, fc=COLOURS[k], ec="black", lw=0.4))
        s.note(x + 7, y + 0.3, name, 6.5)
        y += 5
    out = D.LAYOUT / "drawings"
    out.mkdir(exist_ok=True)
    s.fig.savefig(out / "floorplan.pdf", metadata={"CreationDate": None, "ModDate": None, "Creator": "lay_draw.py", "Producer": None})
    s.fig.savefig(out / "floorplan.svg", metadata={"Date": None, "Creator": "lay_draw.py"})
    s.fig.savefig(out / "floorplan.png", dpi=170, metadata={"Software": "lay_draw.py"})
    print("drawings/floorplan.pdf, .svg, .png written")


def layers() -> None:
    """One picture per copper layer, seen from the front, with the mask openings of the outer layers."""
    board = D.KICAD / f"{D.NAME}.kicad_pcb"
    for no, names in ((1, "F.Cu,F.Mask"), (2, "In1.Cu"), (3, "In2.Cu"), (4, "B.Cu,B.Mask")):
        with tempfile.TemporaryDirectory() as t:
            pdf = Path(t) / "layer.pdf"
            subprocess.run(["kicad-cli", "pcb", "export", "pdf", "--mode-single", "--layers", f"Edge.Cuts,{names}", "-o", str(pdf), str(board)], check=True, capture_output=True)
            k = 300 / 25.4
            x, y, w, h = (str(round(v * k)) for v in (D.PAGE[0] - 1, D.PAGE[1] - 1, D.W + 2, D.H + 2))
            subprocess.run(["pdftoppm", "-r", "300", "-x", x, "-y", y, "-W", w, "-H", h, "-png", "-singlefile", str(pdf), str(D.LAYOUT / "drawings" / f"layer-{no}")], check=True)
    print("drawings/layer-1.png to layer-4.png written")


if __name__ == "__main__":
    main()
    layers()
