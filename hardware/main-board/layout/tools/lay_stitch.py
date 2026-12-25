#!/usr/bin/env python3
"""Places the ground vias that tie the four ground areas together and writes them to ../copper/90-stitch.txt.

    python3 tools/lay_stitch.py       after a change of the copper; then build again

First one beside every signal via that has none near, then always at the spot of ground copper that is farthest from a ground via, until no
spot is farther than REACH. A via goes only where its land stays clear of everything else. The same board always gives the same vias.
"""

from __future__ import annotations

import math
import sys

import numpy as np
import pcbnew
import shapely
from shapely.geometry import Point, box
from shapely.ops import unary_union

import lay_copper as C
import lay_data as D
from lay_build import build
from lay_route_check import Copper, shape

REACH = 5.2                       # mm; the check asks for D.STITCH
STEP = 0.25
FILE = C.COPPER / "90-stitch.txt"


def main() -> int:
    build(copper=[p for p in C.files() if p != FILE])
    board = pcbnew.LoadBoard(str(D.KICAD / f"{D.NAME}.kicad_pcb"))
    c = Copper(board)
    land = D.RULE["via"] / 2
    # everything a new via must keep away from
    # (the 3V3 area on layer 3 may be pierced: it is wide for its 0.5 A, flows round the via, and lay_check.py measures what width is left)
    soft = {("3V3", "L3")}
    hard = [s for (n, la), s in c.area.items() if n != "GND" and (n, la) not in soft]
    for n, la in soft:
        hard += [t[1].buffer(t[2] / 2) for t in c.tracks[n] if t[0] == la] + [Point(v).buffer(land) for v in c.vias[n]]
    foreign = unary_union(hard).buffer(land + 0.25)
    pads = unary_union([p[3] for p in c.all_pads]).buffer(land + 0.25)
    vias = unary_union([Point(v).buffer(0.35 + land + 0.15) for v in c.vias["GND"]])
    lines = unary_union([t[1].buffer(t[2] / 2) for t in c.tracks["GND"]] or [Point(0, 0)]).buffer(0.01)
    spots = [Point(p).buffer(D.SCREW_FREE / 2 + land + 0.1) for p in D.SCREWS.values()] + [Point(p).buffer(D.POST_FREE / 2 + land + 0.1) for p in D.POSTS]
    tail = [box(*b).buffer(land + 0.1) for b in D.TAIL_FREE]
    rules = [shape(z.Outline()).buffer(land + 0.1) for z in list(board.Zones()) + [z for f in board.GetFootprints() for z in f.Zones()]
             if z.GetIsRuleArea() and z.GetDoNotAllowVias()]
    edge = pcbnew.SHAPE_POLY_SET()
    board.GetBoardPolygonOutlines(edge, False)
    free = shape(edge).buffer(-(1.0 + land)).difference(unary_union([foreign, pads, vias, lines, *spots, *tail, *rules]))
    gx, gy = (m.ravel() for m in np.meshgrid(np.arange(0.5, D.W, STEP), np.arange(0.5, D.H, STEP)))
    ok = shapely.contains_xy(free, gx, gy)
    cand = np.column_stack([gx[ok], gy[ok]])
    have = [tuple(v) for v in c.vias["GND"]] + [tuple(p[3].centroid.coords[0]) for p in c.pads["GND"] if p[4]]
    new: list[tuple[float, float]] = []

    def put(near: tuple[float, float], reach: float) -> bool:
        nonlocal cand
        d = np.hypot(cand[:, 0] - near[0], cand[:, 1] - near[1])
        if not len(d) or d.min() > reach:
            return False
        v = tuple(float(x) for x in cand[int(d.argmin())])
        new.append(v)
        have.append(v)
        cand = cand[np.hypot(cand[:, 0] - v[0], cand[:, 1] - v[1]) > 1.0]
        return True

    supply = {"3V3", "5V0", "VBUS", "VBUS_DAMP", "GND"}
    for n in sorted(c.vias):
        for v in sorted(c.vias[n]) if n not in supply else []:
            if min(math.dist(v, h) for h in have) > 2.0:
                put(v, D.RETURN_VIA)
    keep = unary_union([box(*b) for b in D.TAIL_FREE])
    pts = []
    for la in ("F", "L3", "B"):
        sx, sy = (m.ravel() for m in np.meshgrid(np.arange(0.5, D.W, 0.5), np.arange(0.5, D.H, 0.5)))
        inside = shapely.contains_xy(c.on("GND", la).difference(keep), sx, sy)
        pts.append(np.column_stack([sx[inside], sy[inside]]))
    ground = np.unique(np.vstack(pts), axis=0)
    dist = np.min([np.hypot(ground[:, 0] - h[0], ground[:, 1] - h[1]) for h in have], axis=0)
    while True:
        i = int(dist.argmax())
        if dist[i] <= REACH:
            break
        if put(tuple(ground[i]), min(REACH, dist[i] - 0.5)):
            dist = np.minimum(dist, np.hypot(ground[:, 0] - have[-1][0], ground[:, 1] - have[-1][1]))
        else:
            dist[i] = 0.0                      # nothing fits near this spot; the check measures what is left
    new.sort(key=lambda v: (v[1], v[0]))
    text = ["# Ground vias between the four ground areas. Written by tools/lay_stitch.py, not by hand", "", "net GND"]
    text += ["via " + " | ".join(f"{x:.2f},{y:.2f}" for x, y in new[i:i + 8]) for i in range(0, len(new), 8)]
    FILE.write_text("\n".join(text) + "\n", encoding="utf-8")
    build()
    print(f"{len(new)} ground vias written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
