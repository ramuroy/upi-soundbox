#!/usr/bin/env python3
"""Checks the case by computation and writes output/check-results.md. Build first: it reads output/*.stl.

    python check_case.py            all checks; ends with an error code when one fails
    python check_case.py --prove    puts faults in on purpose and shows that the checks find them
"""

from __future__ import annotations

import json
import math
import sys
from pathlib import Path

import numpy as np
import trimesh

import board_input
import soundbox_case as C

BED = (220.0, 220.0)           # common printer
BED_EDGE = 3.0                 # kept free on each side
TOUCH = 0.6                    # mm3. Two meshes that only touch give up to this, from rounding
TRAVEL = 0.5                   # key travel at most: 0.3 +0.2, aratas-omron-B3W-A075-E1-08.pdf p.2
KEY_TOP_TOL = 0.4              # aratas-omron-B32-A077-E1-08.pdf p.3
TAIL = (30.0, 0.5, 28.6)       # display tail: length, tolerance, way along the board (Newhaven p.4, floorplan.md)
TAIL_IN_J2, TAIL_AT_PANEL = 0.85, 1.48       # height of the tail in J2 and over the back of the panel (floorplan.md)
PUSH = 20.0                    # N, greatest force to plug in, gct-USB4105-drawing-revB4.pdf p.1
POWER = 3.0                    # W, all heat inside
ROOM = 45.0                    # hot shop, degrees C
LIMIT_INSIDE = 70.0            # display and key switches: 70 degrees C
PETG = 1.27                    # g/cm3
SPEAKER = {"fs": 250.0, "qts": 1.28, "vas": 0.3, "sd": 22.0, "mass": 200.0}       # Visaton data sheet of article 2012, 11.08.2017


class Report:
    def __init__(self) -> None:
        self.rows: list[tuple] = []
        self.failed: list[str] = []
        self.quiet = False

    def head(self, text: str) -> None:
        self.rows.append(("#", text))

    def check(self, what: str, value, ok: bool, limit: str) -> None:
        shown = f"{value:.2f}" if isinstance(value, float) else str(value)
        self.rows.append((what, shown, limit, "ok" if ok else "**FAILED**"))
        if not ok:
            self.failed.append(what)
            if not self.quiet:
                print(f"FAILED  {what}: {shown}, limit {limit}")

    def low(self, what: str, value: float, limit: float) -> None:
        self.check(what, float(value), value >= limit - 1e-3, f"at least {limit:g}")

    def high(self, what: str, value: float, limit: float) -> None:
        self.check(what, float(value), value <= limit + 1e-3, f"at most {limit:g}")

    def note(self, what: str, value) -> None:
        self.rows.append((what, f"{value:.2f}" if isinstance(value, float) else str(value), "", "for information"))


def pieces(shape, tol: float = 0.02) -> list[trimesh.Trimesh]:
    out = []
    for s in shape.vals():
        for solid in s.Solids():
            v, f = solid.tessellate(tol, 0.15)
            m = trimesh.Trimesh([p.toTuple() for p in v], f)
            m.fix_normals()
            out.append(m)
    return out


def turn(meshes: list, angle: float, move: tuple) -> list:
    m = trimesh.transformations.rotation_matrix(math.radians(angle), (1, 0, 0))
    m[:3, 3] = move
    return [q.copy().apply_transform(m) for q in meshes]


class Case:
    """All parts in the board frame, as meshes."""

    def __init__(self) -> None:
        body = trimesh.load(C.OUTPUT / "body.stl")
        body.apply_translation((C.W / 2, 0, -C.FACE_Z))
        body.apply_transform(trimesh.transformations.rotation_matrix(math.pi, (1, 0, 0)))
        base = trimesh.load(C.OUTPUT / "base.stl")
        self.base_table = base.copy()
        self.base_table.apply_translation((C.W / 2, 0, -C.FLOOR))
        self.printed = {"body": body, "base": self.from_table([self.base_table])[0], "window": pieces(C.build_window())[0]}
        self.bought = {k: pieces(v) for k, v in C.build_bought().items()}

    @staticmethod
    def from_table(meshes: list) -> list:
        return turn([m.copy().apply_translation((0, 0, -C.BOARD_LIFT)) for m in meshes], -C.TILT, (0, 0, 0))

    @staticmethod
    def to_table(meshes: list) -> list:
        return turn(meshes, C.TILT, (0, 0, C.BOARD_LIFT))


def overlap(a: trimesh.Trimesh, others: list, move=(0.0, 0.0, 0.0)) -> float:
    total = 0.0
    for b in others:
        b = b.copy()
        b.apply_translation(move)
        if (b.bounds[0] > a.bounds[1]).any() or (b.bounds[1] < a.bounds[0]).any():
            continue
        x = trimesh.boolean.intersection([a, b], engine="manifold")
        total += abs(x.volume) if len(x.faces) else 0.0
    return total


def gap(a: list, b: list) -> float:
    ma, mb = trimesh.collision.CollisionManager(), trimesh.collision.CollisionManager()
    for i, m in enumerate(a):
        ma.add_object(str(i), m)
    for i, m in enumerate(b):
        mb.add_object(str(i), m)
    return float(ma.min_distance_other(mb))


def around(a: trimesh.Trimesh, others: list, by: float, z: tuple = (0.0,)) -> float:
    """Worst overlap when the others are moved by this much to every side."""
    d = by * math.sqrt(0.5)
    return max(overlap(a, others, (x, y, h)) for h in z for x, y in ((by, 0), (-by, 0), (0, by), (0, -by), (d, d), (-d, d), (d, -d), (-d, -d)))


# ---------------------------------------------------------------------- the checks
def check_input(r: Report) -> None:
    r.head("Input")
    old, now = board_input.geometry(C.BOARD), board_input.geometry(json.loads(json.dumps(board_input.read_board())))
    for what, keys in (("outline, holes, keys, display, socket, antenna, speaker connector", ("mechanics",)), ("small parts, power light", ("parts", "power_led", "programming_row"))):
        same = all(old[q] == now[q] for q in keys)
        r.check(f"board.json matches the layout: {what}", "same" if same else "changed: run board_input.py and build again", same, "same")


def check_parts(r: Report, k: Case) -> None:
    r.head("Parts")
    for name, m in k.printed.items():
        n = len(m.split(only_watertight=False))
        r.check(f"{name}: closed surface, pieces", f"{'closed' if m.is_watertight else 'open'}, {n}", m.is_watertight and n == 1, "closed, 1")
    for name in ("body", "base", "key-jig"):
        size = trimesh.load(C.OUTPUT / f"{name}.stl").extents
        ok = size[0] <= BED[0] - 2 * BED_EDGE and size[1] <= BED[1] - 2 * BED_EDGE
        r.check(f"{name} on the printer bed", f"{size[0]:.1f} x {size[1]:.1f}, {size[2]:.1f} high", bool(ok), f"{BED[0] - 2 * BED_EDGE:g} x {BED[1] - 2 * BED_EDGE:g}")


def check_overlap(r: Report, k: Case) -> None:
    r.head("No part cuts into another (common volume in mm3)")
    names = list(k.printed)
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            r.high(f"{a} and {b}", overlap(k.printed[a], [k.printed[b]]), TOUCH)
    for a in names:
        worst, total = "", 0.0
        for b, meshes in k.bought.items():
            v = overlap(k.printed[a], meshes)
            total += v
            if v > TOUCH:
                worst += f" {b} {v:.1f};"
        r.check(f"{a} and every bought part{':' + worst if worst else ''}", total, not worst, f"at most {TOUCH} each")
    fixed = ("board", "J1", "J2", "J3", "U1", "small parts", "panel", "switch pins", "speaker", "screws, board", "screws, base", "screws, speaker")
    worst = ""
    for i, a in enumerate(fixed):
        for b in fixed[i + 1:]:
            if {a, b} in ({"board", "switch pins"}, {"board", "screws, board"}):
                continue
            few, many = sorted((k.bought[a], k.bought[b]), key=len)
            v = sum(overlap(m, many) for m in few)
            if v > TOUCH:
                worst += f" {a} and {b} {v:.1f};"
    r.check("bought parts among each other", worst or "none", not worst, "none")


def check_clearance(r: Report, k: Case) -> None:
    p, b = k.printed, k.bought
    r.head("Display")
    act = C.ACTIVE
    view = (act[0] - C.VIEW_SIDE, act[1] - C.VIEW_TOP, act[2] + C.VIEW_SIDE, act[3] + C.VIEW_BOTTOM)
    r.high("body over the active area, mm3", overlap(p["body"], pieces(C.plate(act, C.PANEL_FRONT + 0.1, C.FACE_Z + 1))), TOUCH)
    r.low("opening beyond the active area, sides", min(act[0] - view[0], view[2] - act[2]), 1.0)
    r.low("opening beyond the active area, lower edge", view[3] - act[3], 0.7)
    r.low("ledge that holds the panel, narrowest, panel 0.5 off centre", min(view[0] - C.PANEL[0], C.PANEL[2] - view[2]) - 0.5 - 0.1, 1.0)
    r.high("panel moved by 0.6 sideways, still free of its stops, mm3", max(overlap(p["body"], b["panel"], (x, 0, 0)) for x in (-0.6, 0.6)), TOUCH)
    r.high("panel moved by 0.3 up or down, still free of its stops, mm3", max(overlap(p["body"], b["panel"], (0, y, 0)) for y in (-0.3, 0.3)), TOUCH)
    r.low("panel pins to the board, all tolerances against us", C.PANEL_BACK - C.PANEL_PIN - 0.2 - 0.2, 0.3)
    r.low("panel to the window", gap(b["panel"], [p["window"]]), 3.0)
    drop = C.PANEL_BACK + TAIL_AT_PANEL - TAIL_IN_J2
    way = TAIL[2] + 0.8 * drop ** 2 / TAIL[2]                    # 0.8: fits the 0.4 mm of slack that floorplan.md gives for a drop of 4.2 mm
    r.low("slack of the shortest tail, panel in the middle", TAIL[0] - TAIL[1] - way, 0.4)
    r.low("slack of the shortest tail, panel at its lower stop", TAIL[0] - TAIL[1] - way - C.POCKET_Y, 0.2)
    wide, tail = C.M["display"]["tail_wide_part"], C.M["display"]["tail"]
    r.high("body in the room of the tail and its parts, mm3",
           overlap(p["body"], pieces(C.plate((wide[0] - 0.8, wide[1] - 0.8, wide[2] + 0.8, wide[3] + 0.8), 0, C.CHANNEL_Z))
                   + pieces(C.plate((tail[0] - 0.8, tail[1] + 5, tail[2] + 0.8, tail[3]), 0, C.FACE_IN - 0.05))), TOUCH)
    r.note("free height for the parts on the tail, up to the window", C.CHANNEL_Z + C.WINDOW_TAPE)

    r.head("Keys")
    r.high("key tops moved by 0.45 to every side, at rest and fully pressed, mm3", around(p["body"], b["key tops"], 0.45, (0.0, -TRAVEL)), TOUCH)
    r.low("key top over the face, lowest key fully pressed", 10.0 - KEY_TOP_TOL - TRAVEL - C.FACE_Z, 0.0)
    r.check("key top over the face at rest (key maker: 1 to 2 nominal)", 10.0 - C.FACE_Z, 1.0 <= 10.0 - C.FACE_Z <= 2.0, "1 to 2")
    r.low("switches to the inside of the face, tallest switch", C.FACE_IN - 3.55 - 0.4, 0.5)
    r.low("switches to the body, nominal", gap(b["switches"], [p["body"]]), 0.5)
    r.low("key pins to the base and its posts", gap(b["switch pins"], [p["base"]]), 1.2)
    post = gap(b["board"], [p["base"]])
    r.check("posts and strut to the back of the board", post, 0.1 <= post <= 0.35, "0.1 to 0.35")

    r.head("Board and its parts")
    r.high("board moved by 0.6 to every side inside the walls, mm3", around(p["body"], b["board"], 0.6, (-0.05,)), TOUCH)
    for n in ("J1", "J2", "U1", "small parts"):
        r.low(f"{n} to the body", gap(b[n], [p["body"]]), 0.5)
    front = [q for q in C.BOARD["parts"] if q["side"] == "F" and not q["ref"].startswith("SW")]
    tallest = max(front, key=lambda q: q["height"])
    r.low(f"tallest part under the face, {tallest['ref']}, largest height, to the inside of the face", C.FACE_IN - tallest["height"], 1.0)
    r.low("J3 with its plug to body and base", min(gap(b["J3"], [p["body"]]), gap(b["J3"], [p["base"]])), 2.0)
    r.low("J3 with its plug to the speaker", gap(b["J3"], b["speaker"]), 2.0)

    r.head("USB socket and cable")
    w, h = C.M["usb"]["plug_body"]
    r.low("opening larger than the plug body, width and height", min(C.USB_OPENING[0] - w, C.USB_OPENING[1] - h), 0.65)
    r.low("straight plug body in the opening, to the body", gap(b["plug, straight"], [p["body"]]), 0.4)
    r.low("angled plug in the bay, to the body", gap(b["plug, angled"], [p["body"]]), 0.4)
    r.low("plug body reaches into the wall, so the wall carries side loads", C.BULKHEAD_GAP + C.BAY_WALL - C.M["usb"]["plug_gap"], 1.0)
    r.note("room for a straight plug body under the roof, along the plug", C.LIP_Y - C.H - C.M["usb"]["plug_gap"])
    # strut: the thinnest section as a column that is held at the floor only
    height = C.table_point(C.STRUT_Y[1], 0)[1]
    inertia = 6.0 * C.STRUT_X ** 3 / 12
    r.low(f"strut behind the socket: force at which it buckles over the push of {PUSH:g} N", math.pi ** 2 * 1500 * inertia / (4 * height ** 2) / PUSH, 3.0)

    r.head("Speaker")
    r.low("speaker to the body", gap(b["speaker"], [p["body"]]), 2.0)
    r.low("magnet to the strut", gap(b["speaker"], [k.from_table([trimesh.intersections.slice_mesh_plane(k.base_table, (0, 0, 1), (0, 0, 24), cap=False)])[0]]), 1.5)
    r.low("speaker to the board", gap(b["speaker"], b["board"]), 4.0)
    r.low("speaker to the key pins", gap(b["speaker"], b["switch pins"]), 4.0)
    r.low("cone at full stroke to the grille", C.SPEAKER_CONE_RIM + C.SPEAKER_PAD - 1.5, 3.0)

    r.head("Screws, one size: M3 x 6")
    count = sum(len(b[n]) for n in ("screws, board", "screws, base", "screws, speaker"))
    r.note("screws and inserts", f"{count} and {sum(len(b[n]) for n in b if n.startswith('inserts'))}")
    r.low("board screw: thread in the insert", C.SCREW_L - C.T, 3.0)
    r.low("base screw: thread in the insert", C.SCREW_L - C.WALL_MIN, 3.0)
    r.low("speaker screw: thread in the insert", C.SCREW_L - C.SPEAKER_FLANGE, 2.4)
    r.low("board screw: tip to the end of its hole, thinnest board", C.BOARD_SCREW_DEPTH - (C.SCREW_L - C.T * 0.9), 0.05)
    r.low("base screw: tip to the end of its hole", C.BASE_BOSS_DEPTH - (C.SCREW_L - C.WALL_MIN), 1.0)
    r.low("speaker screw: tip to the end of its hole", C.INSERT_L - (C.SCREW_L - C.SPEAKER_FLANGE), 1.0)
    r.low("board screws to the base", gap(b["screws, board"], [p["base"]]), 1.0)
    r.low("board screws to the key pins", gap(b["screws, board"], b["switch pins"]), 1.5)
    r.low("screw heads of the base over the table", C.FOOT_H - (C.SCREW_HEAD_H - (C.FLOOR - C.WALL_MIN)), 3.0)


def check_antenna(r: Report, k: Case) -> None:
    r.head("Antenna: 15 mm free of metal in every direction")
    a = C.M["antenna"]["box"]
    zone = pieces(C.plate(a, 0.0, 1.0))
    metal = ["J1", "J2", "J3", "panel", "speaker", "plug, straight", "plug, angled", "switch pins", "screws, board", "screws, base", "screws, speaker",
             "inserts, board", "inserts, base", "inserts, speaker"]
    for n in metal:
        r.low(f"{n} to the antenna", gap(k.bought[n], zone), C.M["antenna"]["distance"])
    r.low("the cable, wherever it lies in the bay, to the antenna", a[0] - C.BAY_X[1], C.M["antenna"]["distance"])
    r.note("plastic of the body to the antenna, closest", gap([k.printed["body"]], zone))


def check_assembly(r: Report, k: Case) -> None:
    r.head("It can be put together")
    group = [m for n in ("board", "J1", "J2", "J3", "U1", "small parts", "panel", "switches", "switch pins", "key tops") for m in k.bought[n]]
    # the last 6 mm straight in, before that along the rear wall
    worst, slide = 0.0, 0.0
    for d in (0.3, 1, 2, 4, 6, 9, 12, 16, 22, 30, 40, 50, 60, 70, 80):
        options = [0.0] if d <= 6 else [slide + q for q in (0, 1, 2, 4, 6, 8, 11, 14)]
        found = [(overlap(k.printed["body"], group, (0, -q, -d)), q) for q in options]
        least = min(v for v, _ in found)
        worst, slide = max(worst, least), next(q for v, q in found if v <= max(least, TOUCH / 4))
    r.high("board with display and keys goes in (the last 6 mm straight), worst common volume on the way, mm3", worst, TOUCH)
    r.note("the board slides forward by this much while it goes down 80 mm to come out", slide)
    # base: hooked in at the front, then swung up
    base, y0 = k.base_table, k.base_table.bounds[0][1]
    fixed = k.to_table([k.printed["body"]])[0]
    rest = k.to_table([m for n in ("board", "J3", "switch pins", "screws, board") for m in k.bought[n]])
    carried = k.to_table(k.bought["speaker"])
    top = 0.0
    for angle in (0.5, 1, 2, 3, 5, 8, 12, 18):
        best = 1e9
        for back in (0.0, 0.3, 0.6, 1.0, 1.5):
            for down in (0.0, 0.2, 0.4, 0.8):
                t = trimesh.transformations.rotation_matrix(math.radians(-angle), (1, 0, 0), (0, y0, 0))
                t[1, 3] += back
                t[2, 3] -= down
                m = base.copy().apply_transform(t)
                v = overlap(fixed, [m, *[q.copy().apply_transform(t) for q in carried]]) + sum(overlap(m, [q]) for q in rest)
                best = min(best, v)
            if best < TOUCH / 2:
                break
        top = max(top, best)
    r.high("base with speaker swings in around its front edge, worst common volume, mm3", top, TOUCH)
    drop = base.copy().apply_translation((0, 0, -2.0))
    r.low("the front edge holds the base without a screw: common volume when it is pulled down 2 mm, mm3", overlap(fixed, [drop]), 20.0)


def check_walls(r: Report, k: Case) -> None:
    r.head("Wall thickness")
    for name, mesh in (("body", k.printed["body"]), ("base", k.base_table)):
        pts, idx = trimesh.sample.sample_surface(mesh, 160_000, seed=5)
        n = mesh.face_normals[idx]
        caster = trimesh.ray.ray_pyembree.RayMeshIntersector(mesh)
        start = pts - n * 1e-3
        loc, ray, tri = caster.intersects_location(start, -n, multiple_hits=False)
        thick = np.linalg.norm(loc - start[ray], axis=1) + 1e-3
        flat = (mesh.face_normals[tri] * n[ray]).sum(1) < -0.94          # both sides nearly parallel: a wall, not an edge
        q, thick = pts[ray][flat], thick[flat]
        exempt: dict[str, np.ndarray] = {}
        if name == "body":
            x, y, z = q.T
            in_field = (x > C.FIELD_X[0] - 0.1) & (x < C.FIELD_X[1] + 0.1) & (y < C.up(C.CHANNEL_TOP_END) + 0.1) & (z > C.CHANNEL_Z - 0.1)
            exempt["rims around the keys (three lines of a 0.4 nozzle)"] = in_field
            tip = np.zeros(len(q), bool)
            for sx, sy in C.SCREWS.values():
                tip |= (np.hypot(x - sx, y - C.up(sy)) < C.BOSS_TIP_D / 2 + 0.1) & (z < C.BOSS_TIP_H + 0.05)
            exempt["tips of the board bosses, 0.6 high (the board allows 7 mm)"] = tip
        rest = np.ones(len(q), bool)
        for e in exempt.values():
            rest &= ~e
        thin = rest & (thick < C.WALL_MIN - 0.03)
        r.low(f"{name}: thinnest wall, {int(rest.sum())} points", thick[rest].min(), C.WALL_MIN - 0.03)
        if thin.any() and not r.quiet:
            at = q[thin]
            print(f"   thin at, {name}:", [tuple(np.round(v, 1)) + (round(float(t), 2),) for v, t in list(zip(at, thick[thin]))[:: max(1, len(at) // 12)]])
        for what, e in exempt.items():
            if e.any():
                r.low(f"{name}: {what}", thick[e].min(), 1.15)


def check_labels(r: Report, k: Case) -> None:
    r.head("Fields for labels (docs/research/india-compliance.md, sections 2 and 6)")
    for what, (x0, y0, x1, y1) in C.LABELS_FRONT.items():
        r.check(f"front, blank: {what}", f"{x1 - x0:g} x {y1 - y0:g}", y1 - y0 >= 6, "at least 6 high")
    x0, y0, x1, y1 = C.LABEL_UNDER
    r.check("underside", f"{x1 - x0:g} x {y1 - y0:g}", x1 - x0 >= 50 and y1 - y0 >= 30, "at least 50 x 30")
    skin = trimesh.creation.box((x1 - x0, y1 - y0, 1.0))
    skin.apply_translation(((x0 + x1) / 2, (y0 + y1) / 2, -C.FLOOR + 0.5))
    r.high("underside: anything missing in the skin of the field, mm3", skin.volume - overlap(k.base_table, [skin]), TOUCH)


def check_print(r: Report, k: Case) -> None:
    r.head("Printing: what hangs over by more than 45 degrees")
    for name, mesh, down in (("body, face on the bed", k.printed["body"], np.array([0, 0, 1.0])), ("base, floor on the bed", k.base_table, np.array([0, 0, -1.0]))):
        c, n, a = mesh.triangles_center, mesh.face_normals, mesh.area_faces
        level = c @ down
        bad = ((n @ down) > math.cos(math.radians(43))) & (level < level.max() - 0.05)
        if name.startswith("base"):
            foot = level > level.max() - C.GROOVE[1] - 0.05
            screw = np.zeros(len(c), bool)
            for x, y in C.BASE_SCREWS:
                screw |= np.hypot(c[:, 0] - x, c[:, 1] - y) < 5
            r.note(f"{name}: marks for feet and label, 0.4 deep and 0.8 wide", f"{a[bad & foot & ~screw].sum():.0f} mm2")
            r.note(f"{name}: screw head recesses, ring of 2 mm", f"{a[bad & screw].sum():.0f} mm2")
            r.high(f"{name}: anything else, mm2", a[bad & ~foot & ~screw].sum(), 0.5)
            continue
        x, y, z = c.T
        window = (np.abs(z - C.CHANNEL_Z) < 0.05) & (y > C.up(C.CHANNEL_TOP_END) - 0.1)
        channel = (np.abs(z - C.CHANNEL_Z) < 0.05) & ~window
        label = np.abs(z - (C.FACE_Z - C.LABEL_DEPTH)) < 0.05
        usb = (np.abs(x - C.USB_X) < 8) & (np.abs(y - (C.H + 1.8)) < 1.6) & (z < 3)
        tie = (np.abs(x - C.USB_X) < 8) & (y > C.H + 2.5) & (z < C.TIE_TOP_Z)
        vent = (np.abs(z - C.VENT_Z) < C.VENT_L / 2 + 1) & (y > C.H + 4) & ((x < C.BAY_X[0] - 2) | (x > C.BAY_X[1] + 2))
        r.note(f"{name}: window recess, needs support 1.9 high, hidden under the window", f"{a[bad & window].sum():.0f} mm2")
        r.note(f"{name}: drip channels, bridges of 2.6 to 3 mm, no support", f"{a[bad & channel].sum():.0f} mm2")
        r.note(f"{name}: label fields, 0.4 deep, bridges of 10 mm, hidden under the labels", f"{a[bad & label].sum():.0f} mm2")
        r.note(f"{name}: tie tunnel, top of the USB opening, ends of the vents: short bridges", f"{a[bad & (usb | tie | vent)].sum():.0f} mm2")
        rest = bad & ~window & ~channel & ~label & ~usb & ~tie & ~vent
        if a[rest].sum() > 1 and not r.quiet:
            print("   overhang at", [tuple(np.round(v, 1)) for v in c[rest][:: max(1, int(rest.sum()) // 8)]])
        r.high(f"{name}: anything else, mm2", a[rest].sum(), 1.0)


def check_liquid(r: Report, k: Case) -> None:
    r.head("Liquid from above")
    shut = [k.printed["body"], k.printed["window"], *k.bought["key tops"], *k.bought["board"]]
    caster = trimesh.ray.ray_pyembree.RayMeshIntersector(trimesh.util.concatenate(k.to_table(shut)))
    rng = np.random.default_rng(2)

    def entry(points: np.ndarray, elevation: float) -> float:
        """Share of straight lines from inside an opening that reach the open air above this elevation."""
        n = 20000
        az, u = rng.uniform(0, 2 * math.pi, n), rng.uniform(math.sin(math.radians(elevation)), 1, n)
        d = np.c_[np.cos(az) * np.sqrt(1 - u * u), np.sin(az) * np.sqrt(1 - u * u), u]
        p = points[rng.integers(0, len(points), n)]
        return float((~caster.intersects_any(p, d)).mean())

    t = math.tan(math.radians(C.LEAN))
    inside = []
    for x in C.VENT_X:
        for s in np.linspace(-C.VENT_L / 2 + 1, C.VENT_L / 2 - 1, 9):
            z = C.VENT_Z + s * math.cos(math.radians(C.LEAN))
            y = C.LIP_Y - C.LIP - (C.FACE_Z - C.LIP_T - z) * t - C.WALL / math.cos(math.radians(C.LEAN)) - 0.3
            inside.append((x, *C.table_point(y, z)))
    sock = [(C.USB_X + dx, *C.table_point(C.H + 0.3, C.USB_Z)) for dx in (-3, 0, 3)]
    for e in (60, 45, 30):
        for what, pts in (("rear vents", inside), ("USB socket, no cable in", sock)):
            v = entry(np.array(pts), e)
            text = f"{what}: straight ways in for drops that fall at {e} degrees to the counter or steeper"
            if e >= 45:
                r.check(text, f"{100 * v:.1f} %", v == 0.0, "0 %")
            else:
                r.note(text, f"{100 * v:.1f} %")
    r.low("fall of the drip channels, degrees", C.TILT, 15)
    r.low("depth of the drip channels", C.FACE_Z - C.CHANNEL_Z, 1.5)


def numbers(r: Report, k: Case) -> None:
    body, base = k.to_table([k.printed["body"]])[0], k.base_table
    everything = trimesh.util.concatenate([body, base] + k.to_table([m for n in ("key tops", "feet") for m in k.bought[n]]))
    e = everything.extents
    r.head("Size and weight")
    r.note("outside, width x depth x height", f"{e[0]:.0f} x {e[1]:.0f} x {e[2]:.0f}")
    table = -C.FLOOR - C.FOOT_H
    r.note("height of the front edge of the face over the counter", C.table_point(C.OUT_FRONT, C.FACE_Z)[1] - table)
    mb, mp = body.volume / 1000 * PETG, base.volume / 1000 * PETG
    items = [(body, mb), (base, mp), (k.to_table([k.printed["window"]])[0], k.printed["window"].volume / 1000 * 1.2)]
    items += [(k.to_table(k.bought["speaker"])[0], SPEAKER["mass"]), (trimesh.util.concatenate(k.to_table(k.bought["board"])), 60.0),
              (trimesh.util.concatenate(k.to_table(k.bought["switches"])), 25.0), (trimesh.util.concatenate(k.to_table(k.bought["panel"])), 20.0)]
    total = sum(w for _, w in items)
    cy = sum(m.centroid[1] * w for m, w in items) / total
    r.note("weight, g: body, base, all together (board 60, keys 25, panel 20: assumed)", f"{mb:.0f}, {mp:.0f}, {total:.0f}")
    front = C.FEET[0][1]
    key = C.table_point(C.up(C.KEY_Y[-1]), 10)[0]
    force = total / 1000 * 9.81 * (cy - front) / max(front - key, 0.1)
    r.low("force on the lowest key row that would tip the terminal forwards, N (a key needs 2)", force, 20)

    r.head("Heat")
    m = k.to_table(pieces(C.shell(0.0, C.FACE_Z)))[0]
    m = trimesh.intersections.slice_mesh_plane(m, (0, 0, 1), (0, 0, -3.5), cap=False)
    area = float(m.area) / 1e6
    slots = (C.VENT_L - C.VENT_W) * C.VENT_W + math.pi * C.VENT_W ** 2 / 4
    out_a = len(C.VENT_X) * slots / 1e6
    in_a = len(C.INLET_X) * sum((b - a - C.VENT_W) * C.VENT_W + math.pi * C.VENT_W ** 2 / 4 for a, b in C.INLET_Y) / 1e6
    rise = C.table_point(C.H + 14, C.VENT_Z)[1] / 1000

    def heat(dt_air: float, vents: bool) -> float:
        """Heat that leaves when the inside air is this much warmer than the room. Text-book natural convection and radiation."""
        lo, hi = 0.0, dt_air
        for _ in range(60):
            dw = (lo + hi) / 2
            h_out = 1.32 * (max(dw, 1e-6) / 0.1) ** 0.25 + 4 * 0.9 * 5.67e-8 * (273 + ROOM + dw / 2) ** 3
            q_out = h_out * area * dw
            q_in = area * (dt_air - dw) / (1 / 5.0 + C.WALL / 1000 / 0.2)
            lo, hi = (dw, hi) if q_out < q_in else (lo, dw)
        q = h_out * area * lo
        if vents:
            a = 0.6 * out_a * in_a / math.hypot(out_a, in_a)
            q += 1.1 * 1007 * dt_air * a * math.sqrt(2 * 9.81 * rise * dt_air / (273 + ROOM))
        return q

    def warmer(vents: bool) -> float:
        lo, hi = 0.0, 100.0
        for _ in range(60):
            mid = (lo + hi) / 2
            lo, hi = (mid, hi) if heat(mid, vents) < POWER else (lo, mid)
        return lo

    r.note("cooling surface without the underside, cm2", f"{area * 1e4:.0f}")
    r.note("vents: out at the rear, in through the floor, cm2", f"{out_a * 1e4:.1f}, {in_a * 1e4:.1f}")
    closed, vented = warmer(False), warmer(True)
    r.high(f"air inside with {POWER:g} W in a room of {ROOM:g} C, vents open, degrees C", ROOM + vented, LIMIT_INSIDE)
    r.high("the same with every vent blocked, degrees C", ROOM + closed, LIMIT_INSIDE)

    r.head("Sound")
    cavity = k.to_table(pieces(C.shell(C.WALL, C.FACE_IN)))[0]
    cavity = trimesh.intersections.slice_mesh_plane(cavity, (0, 0, 1), (0, 0, 0), cap=True)
    filled = [m for n in ("speaker", "board", "J1", "J2", "J3", "U1", "switches", "panel") for m in k.to_table(k.bought[n])]
    litres = (cavity.volume - overlap(cavity, [body]) - overlap(cavity, [base]) - overlap(cavity, filled)) / 1e6
    fc = SPEAKER["fs"] * math.sqrt(1 + SPEAKER["vas"] / litres)
    r.low("air behind the speaker, litres", litres, 0.5)
    r.high("resonance in this volume, Hz", fc, 320)
    r.note("Q of the speaker in this volume (without the damping of the vents)", SPEAKER["qts"] * fc / SPEAKER["fs"])
    disc = trimesh.creation.cylinder(C.GRILLE_D / 2, 0.5, sections=128)
    disc.apply_translation((C.SPEAKER_X, C.SPEAKER_Y, -1.5))
    open_a = (disc.volume - overlap(base, [disc])) / 0.5 / 100
    r.low("open area of the grille, share of the cone area", open_a / SPEAKER["sd"], 0.6)
    r.note("open area of the grille, cm2; share of its circle", f"{open_a:.1f}; {100 * open_a / (math.pi * C.GRILLE_D ** 2 / 400):.0f} %")
    r.high("slots of the grille and the vents, holes of the drains (a finger is 12)", max(C.GRILLE_SLOT, C.VENT_W, C.DRAIN_D), 3.0)
    r.low("way out under the case: gap over the counter times the edge of the grille, share of the cone area", math.pi * C.GRILLE_D * C.FOOT_H / 100 / SPEAKER["sd"], 0.6)

    r.head("View")
    r.note("shopkeeper, eyes 600 over and 450 in front of the display: degrees off the straight view", abs(math.degrees(math.atan2(0.45, 0.6)) - C.TILT))
    r.note("customer, phone 300 over and 150 behind the display: degrees off the straight view", math.degrees(math.atan2(0.15, 0.30)) + C.TILT)


def run(k: Case | None = None, quiet: bool = False, only=None) -> Report:
    r = Report()
    r.quiet = quiet
    k = k or Case()
    if only is None:
        check_input(r)
    for f in only or (check_parts, check_overlap, check_clearance, check_antenna, check_assembly, check_walls, check_labels, check_print, check_liquid, numbers):
        f(r, k)
    return r


def prove() -> int:
    """Each planted fault must make at least one check fail."""
    def move(k, name, by):
        for m in k.bought[name]:
            m.apply_translation(by)

    def thin(k):
        cut = trimesh.creation.box((20, 1.2, 12))
        cut.apply_translation((45, C.OUT_FRONT + 0.6, -2))
        k.printed["body"] = trimesh.boolean.difference([k.printed["body"], cut], engine="manifold")

    def hole(k):
        cut = trimesh.creation.box((20, 20, 60))
        cut.apply_translation((20, C.LIP_Y - 8, 10))
        k.printed["body"] = trimesh.boolean.difference([k.printed["body"], cut], engine="manifold")

    faults = [("board 1.5 mm too far to the right", lambda k: move(k, "board", (1.5, 0, 0)), (check_overlap, check_clearance)),
              ("key tops 0.6 mm to the left", lambda k: move(k, "key tops", (-0.6, 0, 0)), (check_overlap, check_clearance)),
              ("speaker 6 mm higher", lambda k: move(k, "speaker", (0, 0, 6)), (check_overlap, check_clearance)),
              ("panel 1 mm closer to the keys", lambda k: move(k, "panel", (0, -1, 0)), (check_overlap, check_clearance)),
              ("board screws 30 mm up, one lands at the antenna", lambda k: move(k, "screws, board", (0, 30, 0)), (check_antenna,)),
              ("front wall 1.2 mm thinner in one place", thin, (check_walls,)),
              ("hole in the roof over the vents", hole, (check_liquid,))]
    missed = 0
    lines = ["# Faults put in on purpose", "", "Written by `check_case.py --prove`. Each fault must make at least one check fail.", "", "| Fault | Found by |", "| --- | --- |"]
    for text, plant, checks in faults:
        k = Case()
        plant(k)
        found = run(k, True, checks).failed
        missed += not found
        lines.append(f"| {text} | {'; '.join(found[:3]) if found else '**NOT FOUND**'} |")
        print(lines[-1])
    (C.OUTPUT / "planted-faults.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return missed


def main() -> int:
    if "--prove" in sys.argv:
        return prove()
    r = run()
    n = sum(1 for x in r.rows if x[0] != "#" and x[3] != "for information")
    lines = ["# Check of the case", "", "Written by `check_case.py`. Lengths in mm.", "", f"**{n} checks, {len(r.failed)} failed.**"]
    for x in r.rows:
        if x[0] == "#":
            lines += ["", f"## {x[1]}", "", "| Check | Result | Limit | |", "| --- | --- | --- | --- |"]
        else:
            lines.append("| " + " | ".join(x) + " |")
    (Path(C.OUTPUT) / "check-results.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{n} checks, {len(r.failed)} failed. output/check-results.md written")
    return 1 if r.failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
