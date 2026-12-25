#!/usr/bin/env python3
"""Which panel pin lands on which circuit of J2, found by geometry and not by the formula "41 - pin".

    python3 tools/sb_connector.py              writes ../drawings/display-connector.pdf, .svg and -pairs.csv

The panel and its tail are placed from the Newhaven drawing, the connector is the finished footprint file, turned so
that the tail can enter it. Each tail contact is then paired with the pad column under it. sb_check.py compares the pairs
with the symbol and with the design record.

newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf p.4, drawing 1B:
  back view: tail down, contacts visible (side view: contact side = back), pin 40 left, pin 1 right.
  So from the front, tail down: pin 1 left, pin 40 right, contacts face away from the viewer, towards the board.
molex-54132-4062-SD-54132-064-revG.pdf p.1:
  top view: solder tails up, actuator and tail entry down, "CKT. NO.1 MARK" lower left: circuit 1 left.
  Section J-J: contact point on the bottom side, so contacts that face the board touch. Insertion depth 3.6 mm, contact
  point 1.7 mm from the end of the tail.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pcbnew

HERE = Path(__file__).resolve().parent.parent
FOOTPRINT = "Molex_54132-4062_1x40_P0.5mm_BottomContact"

# Front view of the panel, tail down. Origin: upper left corner of the panel. mm, y down. Newhaven p.4.
PANEL_W, PANEL_H = 50.0, 69.2
AREA = (3.40, 3.05, 43.20, 57.60)                 # active area: x, y, width, height
TAIL_X, TAIL_W, TAIL_L = 14.75, 20.5, 30.0        # tail: left edge, width, length past the panel (±0.5)
WIDE = (TAIL_X - 9.25, TAIL_L - 15.3 - 10.0, 39.0, 10.0)      # wide part of the tail
FIRST, PITCH, CONTACT_W, CONTACT_L, STIFF_L = 0.5, 0.5, 0.35, 3.5, 5.5
# Molex p.1
HOUSING_D, LOCKED, OPENED, INSERT, POINT = 3.95, 5.0, 6.55, 3.6, 1.7
HOUSING_W, ACTUATOR_W = 24.3, 25.5


def tail_contacts() -> dict[int, float]:
    """x of the middle of each contact. The back view has pin 40 at 0.50 mm from the left tail edge; seen from the front
    the view is mirrored, so pin 40 is 0.50 mm from the right edge."""
    right = TAIL_X + TAIL_W
    return {40 - i: right - FIRST - PITCH * i for i in range(40)}


def connector_pads(folder: Path) -> tuple[dict[str, tuple[float, float, float, float]], tuple[float, float]]:
    """Pads of J2 on the board, seen from above: the footprint turned by 180 degrees so that its entry faces the panel."""
    fp = pcbnew.PCB_IO_KICAD_SEXPR().FootprintLoad(str(folder), FOOTPRINT)
    pads, nails = {}, []
    for p in fp.Pads():
        b = p.GetBoundingBox()
        box = tuple(v / 1e6 for v in (b.GetLeft(), b.GetTop(), b.GetRight(), b.GetBottom()))
        if p.GetNumber() == "MP":
            nails.append(box)
        else:
            pads[p.GetNumber()] = box
    # Which side of the footprint is the entry? The nails stand on the entry side of the solder tails (Molex p.1, p.2).
    entry_down = min(n[1] for n in nails) > pads["1"][3]
    assert entry_down, "footprint is not drawn as in the Molex top view"
    rear = pads["1"][3] - 0.3                               # rear edge of the housing in the footprint (p.2 land, p.1 side view)
    cx = TAIL_X + TAIL_W / 2                                # tail centred in the connector
    y_rear = PANEL_H + TAIL_L + (HOUSING_D - INSERT)        # end of the tail stops 0.35 mm inside the rear edge

    def turn(b: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
        return cx - b[2], y_rear - (b[3] - rear), cx - b[0], y_rear - (b[1] - rear)
    out = {n: turn(b) for n, b in pads.items()}
    out.update({f"MP{i}": turn(b) for i, b in enumerate(nails)})
    return out, (cx, y_rear)


def pairs(folder: Path = HERE / "kicad" / "soundbox.pretty") -> dict[int, int]:
    """panel pin -> connector circuit"""
    pads, _ = connector_pads(folder)
    out = {}
    for pin, x in tail_contacts().items():
        under = [int(n) for n, b in pads.items() if n.isdigit() and b[0] - 1e-6 <= x <= b[2] + 1e-6]
        if len(under) != 1:
            raise ValueError(f"panel pin {pin} lies over {under}")
        out[pin] = under[0]
    return out


def draw(pin_names: dict[int, str]) -> None:
    import matplotlib
    matplotlib.use("Agg")
    matplotlib.rcParams.update({"svg.hashsalt": "soundbox", "pdf.fonttype": 42, "font.family": "DejaVu Sans"})
    import matplotlib.pyplot as plt
    from matplotlib.patches import Rectangle

    pads, (cx, y_rear) = connector_pads(HERE / "kicad" / "soundbox.pretty")
    pair = pairs()
    contacts = tail_contacts()
    W, H = 420.0, 297.0
    fig = plt.figure(figsize=(W / 25.4, H / 25.4))

    def axes(x: float, y: float, w: float, h: float, scale: float, x0: float, y0: float):
        """Axes placed in paper mm from the upper left corner, drawn at a true scale."""
        ax = fig.add_axes((x / W, 1 - (y + h) / H, w / W, h / H))
        ax.set_xlim(x0, x0 + w / scale)
        ax.set_ylim(y0 + h / scale, y0)
        ax.axis("off")
        return ax

    def rect(ax, x, y, w, h, **kw):
        ax.add_patch(Rectangle((x, y), w, h, **{"fill": False, "lw": 0.6, "ec": "black", **kw}))

    def both(ax, detail: bool) -> None:
        rect(ax, TAIL_X, PANEL_H, TAIL_W, TAIL_L, fc="#f3d9a4", fill=True, lw=0.5)
        rect(ax, TAIL_X, PANEL_H + TAIL_L - STIFF_L, TAIL_W, STIFF_L, fc="#e2b96a", fill=True, lw=0.5)
        rect(ax, cx - HOUSING_W / 2, y_rear - HOUSING_D, HOUSING_W, HOUSING_D, ec="#1f4e9c", lw=0.9)
        rect(ax, cx - ACTUATOR_W / 2, y_rear - LOCKED, ACTUATOR_W, LOCKED - HOUSING_D, ec="#1f4e9c", lw=0.9)
        rect(ax, cx - ACTUATOR_W / 2, y_rear - OPENED, ACTUATOR_W, OPENED - LOCKED, ec="#1f4e9c", lw=0.5, ls="--")
        for n, b in pads.items():
            rect(ax, b[0], b[1], b[2] - b[0], b[3] - b[1], fc="#c0392b", fill=True, lw=0, alpha=0.9 if detail else 0.8)

    # ---- 1:1
    ax = axes(15, 30, 80, 125, 1, -8, -8)
    rect(ax, 0, 0, PANEL_W, PANEL_H, fc="#e8edf2", fill=True)
    rect(ax, *AREA, fc="#cfe0ee", fill=True, lw=0.4)
    rect(ax, WIDE[0], PANEL_H + WIDE[1], WIDE[2], WIDE[3], fc="#f3d9a4", fill=True, lw=0.5)
    both(ax, False)
    ax.text(25, 33, "DS1\nfront, face up", ha="center", va="center", fontsize=9)
    ax.text(TAIL_X - 1, y_rear - 9, "pin 1", ha="right", fontsize=6)
    ax.text(TAIL_X + TAIL_W + 1, y_rear - 9, "pin 40", ha="left", fontsize=6)
    ax.text(cx - 14, y_rear + 0.6, "circuit 40", ha="right", va="center", fontsize=6, color="#c0392b")
    ax.text(cx + 14, y_rear + 0.6, "circuit 1", ha="left", va="center", fontsize=6, color="#c0392b")
    ax.text(cx, y_rear + 5, "J2, solder tails away from the panel", ha="center", fontsize=6.5, color="#1f4e9c")
    ax.annotate("", (-3, 0), (-3, PANEL_H), arrowprops={"arrowstyle": "<->", "lw": 0.5})
    ax.text(-4, PANEL_H / 2, "69.2", rotation=90, ha="right", va="center", fontsize=6)
    ax.annotate("", (-3, PANEL_H), (-3, PANEL_H + TAIL_L), arrowprops={"arrowstyle": "<->", "lw": 0.5})
    ax.text(-4, PANEL_H + TAIL_L / 2, "30.0 ±0.5", rotation=90, ha="right", va="center", fontsize=6)
    ax.annotate("", (0, -3), (PANEL_W, -3), arrowprops={"arrowstyle": "<->", "lw": 0.5})
    ax.text(PANEL_W / 2, -4, "50.0", ha="center", va="bottom", fontsize=6)
    fig.text(15 / W, 1 - 26 / H, "Scale 1:1, seen from the front of the terminal", fontsize=9, weight="bold")

    # ---- detail
    S = 10.0
    ax = axes(105, 30, 300, 165, S, cx - 15, y_rear - 9.6)
    both(ax, True)
    for pin, x in contacts.items():
        y1 = PANEL_H + TAIL_L
        rect(ax, x - CONTACT_W / 2, y1 - CONTACT_L, CONTACT_W, CONTACT_L, ec="#7a5200", lw=0.4, ls=":")
        ax.text(x, y_rear - 7.0, str(pin), ha="center", va="center", fontsize=6.5)
        c = pair[pin]
        ax.text(x, y_rear + 1.35, str(c), ha="center", va="center", fontsize=6.5, color="#c0392b")
        ax.text(x, y_rear + 1.75, pin_names[c], ha="center", va="top", fontsize=6, rotation=90)
    ax.plot([TAIL_X, TAIL_X + TAIL_W], [PANEL_H + TAIL_L - POINT] * 2, color="#7a5200", lw=0.8, ls="-.")
    for y, t, col in ((y_rear - 7.0, "panel pin", "black"), (y_rear + 1.35, "J2 circuit", "#c0392b"), (y_rear + 2.6, "net", "black")):
        ax.text(cx - 10.3, y, t, ha="right", va="center", fontsize=7, color=col, weight="bold")
    ax.text(cx + 13.2, PANEL_H + TAIL_L - POINT, "contact\npoints", ha="left", va="center", fontsize=6, color="#7a5200")
    fig.text(105 / W, 1 - 26 / H, "Scale 10:1, same view: panel face up, tail straight into J2", fontsize=9, weight="bold")

    text = (
        "How the order was found\n"
        "1. Newhaven drawing (rev11 p.4), back view, tail down: contacts visible, pin 40 left, pin 1 right. Seen from the front it is mirrored: pin 1 left.\n"
        "2. The side view marks the back as the contact side. With the panel face up the contacts face the board. The 54132-4062 touches from below "
        "(Molex SD-54132-064 p.1, section J-J): they meet.\n"
        "3. Molex top view (p.1): solder tails up, entry down, circuit 1 left. To take a tail that comes from above on this page the connector is turned by 180 degrees: circuit 1 right.\n"
        f"4. Pads are read from the finished footprint file, contacts from the panel drawing. Every contact lies over one pad: {sum(p + c == 41 for p, c in pair.items())} of 40 pairs "
        "give circuit + pin = 41.\n"
        "5. Tail width 20.5, connector for 40 circuits at 0.5 mm. Contacts are 3.5 mm long, the contact point lies 1.7 mm from the end; stiffener 5.5 mm, insertion depth 3.6 mm.\n"
        "One fold in the tail turns the contacts away from the board and changes the order. Then this drawing, the symbol and J2 must be done again.\n"
        "Red: copper pads (the L-shaped nail pads as rectangles). Blue: connector (dashed: actuator open). Light brown: tail, darker: stiffener. Dotted: tail contacts, on the far side.")
    fig.text(15 / W, 1 - 208 / H, text, fontsize=8, va="top", linespacing=1.6)
    fig.text(15 / W, 1 - 15 / H, "UPI soundbox, main board: display DS1, its tail and connector J2", fontsize=13, weight="bold")
    fig.text(405 / W, 1 - 15 / H, "A3. Print at 100 %. 25 Dec 2026. Written by tools/sb_connector.py", fontsize=7, ha="right")
    out = HERE / "drawings"
    out.mkdir(exist_ok=True)
    fig.savefig(out / "display-connector.pdf", metadata={"CreationDate": None})
    fig.savefig(out / "display-connector.svg", metadata={"Date": None})


def main() -> int:
    from sb_check import Netlist
    net = Netlist(HERE / "output" / "soundbox-main.net")
    names = {c: net.net_of.get(f"J2.{c}", "open") for c in range(1, 41)}
    draw(names)
    lines = ["Panel pin,J2 circuit,Net"] + [f"{p},{c},{names[c]}" for p, c in sorted(pairs().items())]
    (HERE / "drawings" / "display-connector-pairs.csv").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(lines) - 1} pairs drawn")
    return 0


if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    sys.exit(main())
