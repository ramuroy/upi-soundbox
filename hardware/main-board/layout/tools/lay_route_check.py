"""Checks of the copper: open ends, widths against currents, voltage drop, ground plane, vias, keep-outs, silkscreen.

Used by lay_check.py. Works on the filled board, so it sees the copper the board maker would etch. Lengths in mm.

Formulas
  Temperature rise of a track: I = k * dT^0.44 * A^0.725 with A in square mils, k = 0.048 on the outer and 0.024 on the
  inner layers (IPC-2221B, section 6.2). It is the older and more careful of the two IPC charts: it ignores the ground plane that
  cools the tracks here. The needed width follows for dT = TEMP_RISE at the guaranteed copper thickness.
  Voltage drop: the copper of each net is cut into squares of GRID, every square is a resistor of rho / thickness to its
  neighbours, every via a resistor between the layers; solved for the current that enters at one part and leaves at the other.
"""

from __future__ import annotations

import math
from collections import defaultdict

import numpy as np
import pcbnew
import shapely
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

import lay_copper as C
import lay_data as D

LAYERS = {"F": pcbnew.F_Cu, "L2": pcbnew.In1_Cu, "L3": pcbnew.In2_Cu, "B": pcbnew.B_Cu}
OUTER = ("F", "B")


def shape(poly) -> shapely.Geometry:
    """KiCad polygon set -> shapely, board coordinates."""
    p = pcbnew.SHAPE_POLY_SET(poly)
    p.Unfracture()
    out = []
    for i in range(p.OutlineCount()):
        ring = lambda c: [(c.CPoint(j).x / 1e6 - D.PAGE[0], c.CPoint(j).y / 1e6 - D.PAGE[1]) for j in range(c.PointCount())]
        out.append(Polygon(ring(p.Outline(i)), [ring(p.Hole(i, k)) for k in range(p.HoleCount(i))]).buffer(0))
    return unary_union(out)


def item_shape(item, layer, gap: float = 0.0) -> shapely.Geometry:
    p = pcbnew.SHAPE_POLY_SET()
    item.TransformShapeToPolygon(p, layer, pcbnew.FromMM(gap), 2000, pcbnew.ERROR_INSIDE)
    return shape(p)


def need_width(current: float, layer: str) -> float:
    """Width in mm for the current at TEMP_RISE, IPC-2221B."""
    outer = layer in OUTER
    k, t = (0.048, D.COPPER["outer"]) if outer else (0.024, D.COPPER["inner"])
    area = (current / (k * D.TEMP_RISE ** 0.44)) ** (1 / 0.725)       # square mils
    return area / (t / 0.0254) * 0.0254


def via_ohm(a: str, b: str) -> float:
    z = {"F": 0.0, "L2": 0.14, "L3": 1.375, "B": 1.515}
    return D.COPPER["rho"] * abs(z[a] - z[b]) / (math.pi * D.RULE["drill"] * D.COPPER["via"]) * 1000


class Copper:
    """The copper of the filled board, net by net and layer by layer."""

    def __init__(self, board):
        self.board = board
        self.tracks: dict[str, list] = defaultdict(list)       # net -> (layer, LineString, width)
        self.vias: dict[str, list[tuple[float, float]]] = defaultdict(list)
        self.pads: dict[str, list] = defaultdict(list)         # net -> (ref, number, layer, shape, plated hole)
        self.all_pads: list = []
        parts: dict[tuple[str, str], list] = defaultdict(list)
        at = lambda v: (v.x / 1e6 - D.PAGE[0], v.y / 1e6 - D.PAGE[1])
        for t in board.GetTracks():
            net = D.short(t.GetNetname())
            if t.GetClass() == "PCB_VIA":
                p = at(t.GetPosition())
                self.vias[net].append(p)
                for la in LAYERS:
                    parts[net, la].append(Point(p).buffer(t.GetWidth(LAYERS[la]) / 2e6))
            else:
                la = next(k for k, v in LAYERS.items() if v == t.GetLayer())
                line = LineString([at(t.GetStart()), at(t.GetEnd())])
                self.tracks[net].append((la, line, t.GetWidth() / 1e6))
                parts[net, la].append(line.buffer(t.GetWidth() / 2e6))
        for f in board.GetFootprints():
            for q in f.Pads():
                net = D.short(q.GetNetname())
                for la, no in LAYERS.items():
                    if q.IsOnLayer(no):
                        s = item_shape(q, no)
                        through = q.GetDrillSize().x > 0
                        self.all_pads.append((f.GetReference(), q.GetNumber(), la, s, through, net))
                        if net:
                            self.pads[net].append((f.GetReference(), q.GetNumber(), la, s, through))
                            parts[net, la].append(s)
        self.zones = [z for z in board.Zones() if not z.GetIsRuleArea()]
        for z in self.zones:
            for la, no in LAYERS.items():
                if z.IsOnLayer(no) and z.HasFilledPolysForLayer(no):
                    parts[D.short(z.GetNetname()), la].append(shape(z.GetFilledPolysList(no)))
        self.area = {k: unary_union(v) for k, v in parts.items()}

    def on(self, net: str, layer: str) -> shapely.Geometry:
        return self.area.get((net, layer), Polygon())

    def pad(self, net: str, ref: str, nums: set[str] | None = None) -> shapely.Geometry:
        return unary_union([p[3] for p in self.pads[net] if p[0] == ref and (nums is None or p[1] in nums)])

    def via_group(self, net: str, where: tuple[float, float, float, float]) -> list[tuple[float, float]]:
        x0, y0, x1, y1 = where
        return [v for v in self.vias[net] if x0 <= v[0] <= x1 and y0 <= v[1] <= y1]

    def neck(self, net: str, layer: str, a: shapely.Geometry, b: shapely.Geometry) -> float:
        """Widest strip that still fits all the way from a to b."""
        copper = self.on(net, layer)
        lo, hi = 0.0, 12.0
        for _ in range(9):
            w = (lo + hi) / 2
            thin = copper.buffer(-w / 2, join_style="mitre")
            pieces = [p.buffer(w / 2 + 0.005) for p in getattr(thin, "geoms", [thin]) if not p.is_empty]
            lo, hi = (w, hi) if any(p.intersects(a) and p.intersects(b) for p in pieces) else (lo, w)
        return lo

    def drop(self, net: str, source: shapely.Geometry, sink: shapely.Geometry, current: float, layers=("F", "L3", "B"), room=None, grid: float = 0.2) -> float:
        """Voltage in mV between two groups of pads on layer F when the current flows from one to the other."""
        x0, y0, x1, y1 = room or unary_union([self.on(net, la) for la in layers]).bounds
        xs, ys = np.arange(x0 + grid / 2, x1, grid), np.arange(y0 + grid / 2, y1, grid)
        gx, gy = np.meshgrid(xs, ys)
        full = {"F": D.COPPER["outer"], "B": D.COPPER["outer"], "L2": D.COPPER["inner"], "L3": D.COPPER["inner"]}
        g = np.array([full[la] / D.COPPER["rho"] / 1000 for la in layers])                  # 1/mOhm of one square; all conductances in 1/mOhm
        cu = np.stack([shapely.contains_xy(self.on(net, la), gx, gy) for la in layers])
        src, snk = (np.zeros_like(cu) for _ in range(2))
        f = layers.index("F")
        for area, mask in ((source, src), (sink, snk)):
            mask[f] = shapely.contains_xy(area.buffer(grid / 2), gx, gy) & cu[f]
            for la in layers:                                                               # plated holes reach every layer
                for p in self.pads[net]:
                    if p[4] and p[2] == la and area.intersects(p[3]):
                        mask[layers.index(la)] |= shapely.contains_xy(p[3], gx, gy) & cu[layers.index(la)]
        links = []
        for v in self.vias[net]:
            j, i = int((v[1] - y0) / grid), int((v[0] - x0) / grid)
            if 0 <= j < len(ys) and 0 <= i < len(xs):
                on = [k for k in range(len(layers)) if cu[k, j, i]]
                links += [(a, b, j, i, 1 / via_ohm(layers[a], layers[b])) for a, b in zip(on, on[1:])]
        la, lb, lj, li, lg = (np.array(c) for c in zip(*links)) if links else [np.array([], int)] * 5

        right, down = cu[:, :, 1:] & cu[:, :, :-1], cu[:, 1:] & cu[:, :-1]

        def flow(v):
            out = np.zeros_like(v)
            d = (v[:, :, 1:] - v[:, :, :-1]) * right * g[:, None, None]
            out[:, :, 1:] += d
            out[:, :, :-1] -= d
            d = (v[:, 1:] - v[:, :-1]) * down * g[:, None, None]
            out[:, 1:] += d
            out[:, :-1] -= d
            if len(links):
                d = (v[la, lj, li] - v[lb, lj, li]) * lg
                np.add.at(out, (la, lj, li), d)
                np.add.at(out, (lb, lj, li), -d)
            return out

        free = cu & ~src
        diag = np.zeros(cu.shape)
        diag[:, :, 1:] += right * g[:, None, None]
        diag[:, :, :-1] += right * g[:, None, None]
        diag[:, 1:] += down * g[:, None, None]
        diag[:, :-1] += down * g[:, None, None]
        if len(links):
            np.add.at(diag, (la, lj, li), lg)
            np.add.at(diag, (lb, lj, li), lg)
        inv = np.where(free & (diag > 0), 1 / np.maximum(diag, 1e-30), 0.0)
        r = np.where(snk, current / max(snk.sum(), 1), 0.0) * free                         # A per square; the result is in mV
        v = np.zeros(cu.shape)
        z = r * inv
        p, rz = z.copy(), float((r * z).sum())
        goal = rz * 1e-10
        for _ in range(12000):
            q = flow(p) * free
            a = rz / float((p * q).sum())
            v += a * p
            r -= a * q
            z = r * inv
            new = float((r * z).sum())
            if new < goal:
                break
            p = z + new / rz * p
            rz = new
        else:
            return math.inf
        return float(v[snk].mean()) if snk.any() and src.any() else math.inf


def check_copper(k) -> None:
    """All checks of this file; k is the Checker of lay_check.py."""
    c = Copper(k.board)
    k.copper = c
    add, most, least, R = k.add, k.most, k.least, D.RULE

    g = "Copper, general"
    now, old = C.fingerprint(k.board), C.reviewed()
    drawn = {n for n in list(c.tracks) + [D.short(z.GetNetname()) for z in c.zones] if n in now and n != "GND"}
    stale = sorted(n for n in drawn if old.get(n) != now[n])
    add(g, "pads of every net where they were when its copper was reviewed (copper/reviewed.csv)", " ".join(stale) or f"{len(drawn)} nets", "none moved", not stale)
    thin = defaultdict(list)
    for net, ts in c.tracks.items():
        want = R["pair_track"] if net.startswith("USB_D") else R["track"]
        for la, line, w in ts:
            if w < want - 1e-6:
                thin[net].append(w)
    add(g, "no track thinner than 0.20 (USB pair 0.16)", " ".join(sorted(thin)) or "none", "none", not thin)
    inner = sorted({n for n, ts in c.tracks.items() for t in ts if t[0] == "L2"} | {D.short(z.GetNetname()) for z in c.zones if z.IsOnLayer(LAYERS["L2"])} - {"GND"})
    add(g, "layer 2 carries nothing but the ground plane", " ".join(inner) or "yes", "yes", not inner)
    inner = sorted({n for n, ts in c.tracks.items() for t in ts if t[0] == "L3"} | {D.short(z.GetNetname()) for z in c.zones if z.IsOnLayer(LAYERS["L3"])})
    add(g, "layer 3 carries only supplies and ground", " ".join(inner), "3V3 5V0 GND VBUS", set(inner) <= {"3V3", "5V0", "GND", "VBUS"})
    sharp = []
    for net, ts in c.tracks.items():
        ends = defaultdict(list)
        for la, line, w in ts:
            (x0, y0), (x1, y1) = line.coords
            ends[la, round(x0, 3), round(y0, 3)].append((x1 - x0, y1 - y0))
            ends[la, round(x1, 3), round(y1, 3)].append((x0 - x1, y0 - y1))
        for (la, x, y), ds in ends.items():
            if any(p[2] == la and p[3].distance(Point(x, y)) < 0.01 for p in c.pads[net]) or any(math.dist(v, (x, y)) < 0.35 for v in c.vias[net]):
                continue
            for i, a in enumerate(ds):
                for b in ds[i + 1:]:
                    if (a[0] * b[0] + a[1] * b[1]) / (math.hypot(*a) * math.hypot(*b)) > 0.01:
                        sharp.append(f"{net} {la} {x:.1f},{y:.1f}")
    add(g, "corners sharper than 90 degrees outside pads", "; ".join(sharp[:5]) or "none", "none", not sharp)

    g = f"Power paths (IPC-2221B, {D.TEMP_RISE:g} K rise, copper {D.COPPER['outer'] * 1000:g} µm outside, {D.COPPER['inner'] * 1000:g} µm inside)"
    for text, net, la, a, b, amps in D.POWER_PATHS:
        find = lambda w: c.pad(net, w[0], w[1]).buffer(0.1) if isinstance(w[0], str) else unary_union([Point(v).buffer(0.35) for v in c.via_group(net, w)])
        p, q = find(a), find(b)
        have = c.neck(net, la, p, q) if not p.is_empty and not q.is_empty else 0.0
        want = need_width(amps, la)
        add(g, f"{text}: narrowest place for {amps:g} A on layer {la}", have, f"at least {want:.2f}", have >= want)
    for text, net, where, amps in D.POWER_VIAS:
        n = len(c.via_group(net, where))
        least(g, f"{text}: vias for {amps:g} A at {D.VIA_AMPS:g} A each", n, math.ceil(amps / D.VIA_AMPS))
    for net, ref, wide, part in D.WIDE_TRACKS:
        slim = [line for la, line, w in c.tracks[net] if w < wide - 1e-6]
        far = max((line.hausdorff_distance(c.pad(net, ref).centroid) for line in slim), default=0.0)
        most(g, f"{net}: track thinner than {wide:g} only within this distance of {ref}", far, part)

    size = sum(shape(z.GetFilledPolysList(z.GetLayer())).area for z in c.zones if D.short(z.GetNetname()) == "VBUS")
    most(g, "copper areas of VBUS before the eFuse, mm² (docs/research/india-compliance.md section 2, point 4)", size, D.VBUS_AREA)

    g = f"Voltage drop at {D.PEAK_AMPS:g} A, copper at 60 °C"
    if k.drc:
        vbus = c.drop("VBUS", c.pad("VBUS", "J1"), c.pad("VBUS", "U2"), D.PEAK_AMPS)
        five = c.drop("5V0", c.pad("5V0", "U2"), c.pad("5V0", "U5"), D.PEAK_AMPS)
        gnd = c.drop("GND", c.pad("GND", "J1"), c.pad("GND", "U5"), D.PEAK_AMPS, layers=("F", "L2", "L3", "B"), room=(38, 0.5, 89.5, 66), grid=0.25)
        chip = D.PEAK_AMPS * D.EFUSE_OHM * 1000
        most(g, "J1 to U2 (VBUS), mV", vbus, 15.0)
        most(g, "U2 to U5 (5V0), mV", five, 25.0)
        most(g, "U5 back to J1 (ground), mV", gnd, 15.0)
        most(g, f"all copper and the eFuse at {D.EFUSE_OHM * 1000:g} mOhm, mV", vbus + five + gnd + chip, 75.0)

    g = "Ground plane under fast lines"
    plane = c.on("GND", "L2")
    for name, nets, side in (("USB pair", ("USB_DP_J1", "USB_DN_J1"), 0.5), ("display clock", ("LCD_SCLK_J2", "LCD_SCLK"), 0.4),
                             ("display data, select and command lines", ("LCD_MOSI", "LCD_DC", "LCD_CS"), 0.3)):
        lines = [t[1] for n in nets for t in c.tracks[n] if t[0] == "F"]
        # the pins themselves need holes in the plane: leave out the last bit at vias of the same nets
        own = unary_union([Point(v).buffer(1.0) for n in nets for v in c.vias[n]] or [Polygon()])
        way = unary_union([ln.buffer(side) for ln in lines]).difference(own) if lines else Polygon()
        open_ = way.difference(plane).area if not way.is_empty else 99.0
        most(g, f"{name}: open area in layer 2 within {side:g} of the tracks, mm²", open_, 0.02)
    slots = []
    for poly in getattr(plane, "geoms", [plane]):
        for ring in poly.interiors:
            h = Polygon(ring)
            x0, y0, x1, y1 = h.bounds
            size = math.hypot(x1 - x0, y1 - y0)
            if size > D.PLANE_HOLE and not any(p[4] and h.distance(p[3]) < 1.0 for p in c.all_pads):
                slots.append((size, f"{(x0 + x1) / 2:.1f},{(y0 + y1) / 2:.1f}"))
    add(g, f"holes in the plane longer than {D.PLANE_HOLE:g}, away from plated and bare holes", "; ".join(f"{s:.1f} at {w}" for s, w in slots) or "none", "none", not slots)

    g = "USB pair"
    dp, dn = ([t for t in c.tracks[n] if t[0] == "F"] for n in ("USB_DP_J1", "USB_DN_J1"))
    add(g, "layer changes and other layers between J1 and R19, R20", sum(len(c.vias[n]) + len([t for t in c.tracks[n] if t[0] != "F"]) for n in ("USB_DP_J1", "USB_DN_J1")), "0",
        not any(c.vias[n] or [t for t in c.tracks[n] if t[0] != "F"] for n in ("USB_DP_J1", "USB_DN_J1")))
    from_u6 = {}
    for n, ts, r in (("USB_DP_J1", dp, "R19"), ("USB_DN_J1", dn, "R20")):
        from_u6[n] = path_length(ts, c.pad(n, "U6"), c.pad(n, r))
    most(g, "difference of D+ and D- from U6 to the resistors", abs(from_u6["USB_DP_J1"] - from_u6["USB_DN_J1"]), 2.0)
    most(g, "longer line, U6 to the resistor", max(from_u6.values()), 40.0)
    a, b = (unary_union([t[1] for t in ts if t[1].length > 2]) for ts in (dp, dn))
    pitch = R["pair_track"] + R["pair_gap"]
    side = sum(ln.length for _, ln, _ in dp if ln.length > 2 and abs(ln.interpolate(0.5, normalized=True).distance(b) - pitch) < 0.01) if dp and dn else 0.0
    add(g, f"length of D+ that runs {pitch:.2f} beside D-, share, the links between the contacts included", side / max(sum(t[1].length for t in dp), 1e-9), "at least 0.60", side >= 0.60 * sum(t[1].length for t in dp))
    most(g, "impedance off 90 ohm, percent (IPC-2141 formula, see fabrication.md)", abs(pair_ohm(R["pair_track"], R["pair_gap"]) / 90 - 1) * 100, 10.0)

    g = "Vias"
    every = [(n, v) for n, vs in c.vias.items() for v in vs]
    in_pad = []
    pad_tree = {la: shapely.STRtree([p[3] for p in c.all_pads if p[2] == la and not p[4]]) for la in OUTER}
    pad_list = {la: [p for p in c.all_pads if p[2] == la and not p[4]] for la in OUTER}
    thermal = c.pad("GND", "U1", {"41"})
    for n, v in every:
        land = Point(v).buffer(R["via"] / 2 + 0.05)
        for la in OUTER:
            for i in pad_tree[la].query(land):
                p = pad_list[la][i]
                if p[3].intersects(land) and not (p[0] == "U1" and p[1] == "41"):
                    in_pad.append(f"{n} {v[0]:.1f},{v[1]:.1f} at {p[0]}.{p[1]}")
    add(g, "vias in or against a pad that is soldered or probed (0.05 of mask between them)", "; ".join(in_pad[:6]) or "none", "none", not in_pad)
    bare = [t for t in k.board.GetTracks() if t.GetClass() == "PCB_VIA" and not (t.IsTented(pcbnew.F_Mask) and t.IsTented(pcbnew.B_Mask))]
    add(g, "vias covered with solder mask on both sides", f"{len(bare)} open" if bare else f"{len(every)} vias", "all", not bare)
    ground = c.vias["GND"] + [tuple(p[3].centroid.coords[0]) for p in c.pads["GND"] if p[4]]
    near = lambda v: min((math.dist(v, q) for q in ground), default=99.0)
    slow = {"3V3", "5V0", "VBUS", "VBUS_DAMP", "GND"}
    lonely = sorted(((near(v), n, v) for n, v in every if n not in slow | D.NO_RETURN), reverse=True)
    if lonely:
        d, n, v = lonely[0]
        most(g, f"signal via to the next ground via (without the DC measuring lines and the test pads of D+ and D-), farthest: {n} at {v[0]:.1f},{v[1]:.1f}", d, D.RETURN_VIA)
    far = 0.0
    spot = (0.0, 0.0)
    tree = shapely.STRtree([Point(q) for q in ground])
    for la in ("F", "L3", "B"):
        gnd = c.on("GND", la)
        x0, y0, x1, y1 = gnd.bounds
        gx, gy = (m.ravel() for m in np.meshgrid(np.arange(x0, x1, 1.0), np.arange(y0, y1, 1.0)))
        inside = shapely.contains_xy(gnd.difference(unary_union([box(*b) for b in D.TAIL_FREE])), gx, gy)
        pts = shapely.points(gx[inside], gy[inside])
        _, dist = tree.query_nearest(pts, return_distance=True, all_matches=False)
        if len(dist) and dist.max() > far:
            far = float(dist.max())
            i = int(dist.argmax())
            spot = (pts[i].x, pts[i].y)
    most(g, f"ground copper to the next ground via, except under the display tail, farthest at {spot[0]:.0f},{spot[1]:.0f}", far, D.STITCH)
    for text, net, where, want in D.HEAT_VIAS:
        least(g, f"heat vias, {text}", len(c.via_group(net, where)), want)

    tight = (99.0, "")
    for la in OUTER:
        found = [p for p in c.all_pads if p[2] == la and not p[4]]
        tree_ = shapely.STRtree([p[3] for p in found])
        for i, p in enumerate(found):
            for j in tree_.query(p[3].buffer(0.4)):
                q = found[j]
                if j > i and (p[0], p[1]) != (q[0], q[1]) and p[3].distance(q[3]) > 0:
                    tight = min(tight, (p[3].distance(q[3]), f"{p[0]}.{p[1]} and {q[0]}.{q[1]}"))
    least(g, f"gap between two pads, closest {tight[1]}: less would need a solder dam (assembly page of the board maker)", tight[0], D.PAD_GAP)

    g = "Free areas"
    live = [(n, la, s) for (n, la), s in c.area.items()]
    edge = pcbnew.SHAPE_POLY_SET()
    k.board.GetBoardPolygonOutlines(edge, False)
    rim = shape(edge).exterior
    ends = [(s.distance(rim), n, la) for n, la, s in live]
    d, n, la = min(ends)
    least(g, f"copper to the board edge, closest {n} on layer {la}", d + 0.002, R["edge"])         # corners are polygons
    ant = k.fps["U1"].Zones()[0]
    zone = shape(ant.Outline())
    add(g, "copper inside the antenna area, on any layer", "; ".join(f"{n} {la}" for n, la, s in live if s.intersects(zone)) or "none", "none", not any(s.intersects(zone) for *_, s in live))
    for name, spots, size, layers in (("screw circles, layers 1 and 4", D.SCREWS.values(), D.SCREW_FREE, OUTER), ):
        circles = unary_union([Point(p).buffer(size / 2 - 0.02) for p in spots])
        hit = sorted({f"{n} {la}" for n, la, s in live if la in layers and s.intersects(circles)})
        add(g, f"copper in the {name}", " ".join(hit) or "none", "none", not hit)
    posts = unary_union([Point(p).buffer(D.POST_FREE / 2) for p in D.POSTS])
    hit = sorted({n for n, ts in c.tracks.items() for t in ts if t[0] == "B" and t[1].buffer(t[2] / 2).intersects(posts)}
                 | {n for n, v in every if Point(v).buffer(0.35).intersects(posts)} | {n for n, la, s in live if la == "B" and n != "GND" and s.intersects(posts)})
    add(g, "tracks and vias on the back under the case posts", " ".join(hit) or "none", "none", not hit)
    coil = [z for z in k.fps["L1"].Zones() if z.GetIsRuleArea()]
    under = shape(coil[0].Outline()) if coil else box(0, 0, 1, 1)
    hit = sorted({n for n, la, s in live if la == "F" and s.intersection(under).area > 1e-4} | {n for n, v in every if Point(v).buffer(0.35).intersects(under)})
    add(g, "copper on layer 1 and vias under the coil L1", " ".join(hit) or "none", "none", not hit)

    g = "Silkscreen"
    for side, silk, mask in (("front", pcbnew.F_SilkS, pcbnew.F_Mask), ("back", pcbnew.B_SilkS, pcbnew.B_Mask)):
        ink, names = pcbnew.SHAPE_POLY_SET(), 0
        items = [d for d in k.board.GetDrawings() if d.GetLayer() == silk]
        for f in k.board.GetFootprints():
            items += [d for d in list(f.GraphicalItems()) + list(f.GetFields()) if d.GetLayer() == silk and (d.GetClass() == "PCB_SHAPE" or d.IsVisible())]
        for d in items:
            d.TransformShapeToPolygon(ink, silk, 0, 5000, pcbnew.ERROR_INSIDE)
        hit = []
        inked = shape(ink)
        for f in k.board.GetFootprints():
            for q in f.Pads():
                if q.IsOnLayer(mask) and item_shape(q, mask, 0.0).intersection(inked).area > 1e-4:
                    hit.append(f"{f.GetReference()}.{q.GetNumber()}")
        add(g, f"ink on a pad, {side}", " ".join(hit[:8]) or "none", "none", not hit)


def path_length(tracks: list, a: shapely.Geometry, b: shapely.Geometry) -> float:
    """Shortest way along the tracks from pad a to pad b."""
    graph = defaultdict(dict)
    for _, line, _ in tracks:
        p, q = ((round(x, 3), round(y, 3)) for x, y in line.coords)
        graph[p][q] = graph[q][p] = line.length
    todo = {p: 0.0 for p in graph if a.distance(Point(p)) < 0.01}
    done: dict = {}
    while todo:
        p = min(todo, key=todo.get)
        d = todo.pop(p)
        done[p] = d
        if b.distance(Point(p)) < 0.01:
            return d
        for q, w in graph[p].items():
            if q not in done and d + w < todo.get(q, math.inf):
                todo[q] = d + w
    return math.inf


def pair_ohm(width: float, gap: float) -> float:
    """Differential impedance of an outer pair, IPC-2141: Z0 of the single track, then the factor for the gap."""
    h, t = 0.105, 0.035
    single = 87 / math.sqrt(D.ER + 1.41) * math.log(5.98 * h / (0.8 * width + t))
    return 2 * single * (1 - 0.48 * math.exp(-0.96 * gap / h))
