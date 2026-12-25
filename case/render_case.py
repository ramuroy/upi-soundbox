#!/usr/bin/env python3
"""Pictures of the case: a small ray tracer with soft shadows. Reads output/*.stl, so build first.

    python render_case.py                  all pictures into pictures/
    python render_case.py hero exploded    only these
    python render_case.py --draft hero     small and quick
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

import numpy as np
import trimesh
from PIL import Image, ImageDraw, ImageFont

import soundbox_case as C

PICTURES = Path(__file__).resolve().parent / "pictures"

# colour, gloss
COLOURS = {
    "body": ((0.74, 0.735, 0.71), 0.04), "base": ((0.23, 0.25, 0.28), 0.05), "window": ((0.025, 0.028, 0.032), 0.55),
    "picture": ((0.93, 0.95, 0.97), 0.25), "dark": ((0.06, 0.07, 0.08), 0.2), "red dot": ((1.0, 0.16, 0.08), 0.0),
    "key": ((0.10, 0.105, 0.115), 0.25), "key green": ((0.10, 0.50, 0.24), 0.25), "key red": ((0.72, 0.11, 0.09), 0.25),
    "key yellow": ((0.93, 0.68, 0.08), 0.25), "legend": ((0.96, 0.96, 0.95), 0.0),
    "board": ((0.05, 0.28, 0.17), 0.15), "part": ((0.16, 0.16, 0.18), 0.1), "metal": ((0.66, 0.67, 0.69), 0.5), "brass": ((0.80, 0.62, 0.28), 0.4),
    "speaker": ((0.30, 0.31, 0.34), 0.15), "magnet": ((0.42, 0.43, 0.46), 0.3), "rubber": ((0.05, 0.05, 0.055), 0.05), "panel": ((0.62, 0.66, 0.70), 0.35),
    "cable": ((0.12, 0.12, 0.13), 0.15), "table": ((0.60, 0.565, 0.51), 0.0), "paper": ((0.965, 0.965, 0.96), 0.0), "cut": ((0.88, 0.45, 0.22), 0.0),
    "cut base": ((0.20, 0.45, 0.70), 0.0),
}


def mesh_of(shape, tol: float = 0.05) -> trimesh.Trimesh:
    out = []
    for s in shape.vals():
        v, f = s.tessellate(tol, 0.2)
        out.append(trimesh.Trimesh([p.toTuple() for p in v], f, process=False))
    return trimesh.util.concatenate(out)


def table_matrix() -> np.ndarray:
    a = math.radians(C.TILT)
    c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0, 0], [0, c, -s, 0], [0, s, c, C.BOARD_LIFT], [0, 0, 0, 1]], float)


class Scene:
    """Meshes in the table frame, each with a colour."""

    def __init__(self) -> None:
        self.meshes: list[trimesh.Trimesh] = []
        self.names: list[str] = []
        self.colours: list[str] = []

    def add(self, name: str, mesh: trimesh.Trimesh, colour: str) -> None:
        self.names.append(name)
        self.meshes.append(mesh)
        self.colours.append(colour)

    def only(self, *drop: str) -> "Scene":
        s = Scene()
        for n, m, c in zip(self.names, self.meshes, self.colours):
            if n not in drop:
                s.add(n, m, c)
        return s

    def moved(self, shifts: dict[str, tuple]) -> "Scene":
        s = Scene()
        for n, m, c in zip(self.names, self.meshes, self.colours):
            t = shifts.get(n)
            if t is not None:
                m = m.copy()
                m.apply_translation(t)
            s.add(n, m, c)
        return s

    def cut(self, point: tuple, normal: tuple, whole: tuple = ()) -> "Scene":
        """Take away everything on the side the normal points to. Printed parts get a coloured cut face."""
        s = Scene()
        for n, m, c in zip(self.names, self.meshes, self.colours):
            if n in whole:
                s.add(n, m, c)
                continue
            bodies = m.split(only_watertight=False) if n not in ("body", "base") else [m]
            kept, caps = [], []
            for b in bodies:
                b.merge_vertices()
                d = (b.vertices - np.array(point)) @ np.array(normal, float)
                if d.max() <= 0:
                    kept.append(b)
                    continue
                if d.min() >= 0:
                    continue
                part = trimesh.intersections.slice_mesh_plane(b, -np.array(normal, float), point, cap=b.is_watertight)
                if len(part.faces) == 0:
                    continue
                on = np.abs((part.triangles_center - np.array(point)) @ np.array(normal, float)) < 1e-4
                if on.any():
                    caps.append(part.submesh([np.nonzero(on)[0]], append=True))
                if (~on).any():
                    kept.append(part.submesh([np.nonzero(~on)[0]], append=True))
            if kept:
                s.add(n, trimesh.util.concatenate(kept), c)
            if caps:
                s.add(n + " cut", trimesh.util.concatenate(caps), {"body": "cut", "base": "cut base"}.get(n, c))
        return s


def text_mesh(text: str, size: float, x: float, y: float, z: float, turn: float = 0.0):
    return mesh_of(C.lettering(text, size, 0, 0).rotate((0, 0, 0), (0, 0, 1), turn).translate((x, y, z)))


def demo_code(n: int = 49, seed: int = 7) -> np.ndarray:
    """A pattern that looks like a QR code. It holds no address and cannot be scanned."""
    rng = np.random.default_rng(seed)
    g = rng.random((n, n)) < 0.48
    for i, j in ((0, 0), (0, n - 7), (n - 7, 0)):
        g[max(i - 1, 0):i + 8, max(j - 1, 0):j + 8] = False
        g[i:i + 7, j:j + 7] = True
        g[i + 1:i + 6, j + 1:j + 6] = False
        g[i + 2:i + 5, j + 2:j + 5] = True
    return g


def whole_scene() -> Scene:
    tb = table_matrix()
    s = Scene()

    def add(name, mesh, colour, table=False):
        if not table:
            mesh.apply_transform(tb)
        s.add(name, mesh, colour)

    body = trimesh.load(C.OUTPUT / "body.stl")
    body.apply_translation((C.W / 2, 0, -C.FACE_Z))
    body.apply_transform(trimesh.transformations.rotation_matrix(math.pi, (1, 0, 0)))
    add("body", body, "body")
    base = trimesh.load(C.OUTPUT / "base.stl")
    base.apply_translation((C.W / 2, 0, -C.FLOOR))
    add("base", base, "base", table=True)

    # window with its print: a black sheet, the clear area shown as a lit picture
    win = mesh_of(C.build_window())
    add("window", win, "window")
    x0, y0, x1, y1 = C.ACTIVE
    z = C.FACE_Z + 0.02
    pic = trimesh.creation.box((x1 - x0, y1 - y0, 0.02))
    pic.apply_translation(((x0 + x1) / 2, C.up((y0 + y1) / 2), z))
    add("picture", pic, "picture")
    g = demo_code()
    m = 0.72                                                       # 4 pixels per module, QR version 8: 35.3 mm wide
    cx, cy = (x0 + x1) / 2, C.up(y1) + 23.0
    cells = []
    for i, j in zip(*np.nonzero(g)):
        b = trimesh.creation.box((m, m, 0.02))
        b.apply_translation((cx + (j - 24) * m, cy - (i - 24) * m, z + 0.02))
        cells.append(b)
    add("code", trimesh.util.concatenate(cells), "dark")
    add("amount", text_mesh("Rs 250.00", 6.0, cx, C.up(y0) - 7.0, z + 0.01), "dark")
    lx, ly = C.BOARD["power_led"]
    dot = trimesh.creation.cylinder(1.0, 0.02)
    dot.apply_translation((lx, C.up(ly), z))
    add("led", dot, "red dot")

    special = {"CLR": "key yellow", "X": "key red", "OK": "key green"}
    shapes = C.build_bought()
    caps = mesh_of(shapes["key tops"]).split(only_watertight=False)
    legends = []
    for (x, y), legend in zip(C.KEYS, C.KEY_LEGENDS):
        cap = min(caps, key=lambda q: np.hypot(*(q.bounds.mean(axis=0)[:2] - (x, C.up(y)))))
        add(f"key {legend}", cap, special.get(legend, "key"))
        legends.append(text_mesh(legend, C.legend_size(legend), x, C.up(y), 9.95))
    add("legends", trimesh.util.concatenate(legends), "legend")

    colour = {"board": "board", "small parts": "part", "J1": "metal", "J2": "legend", "J3": "legend", "U1": "metal", "switches": "part", "switch pins": "metal",
              "panel": "panel", "panel pins": "panel", "speaker": "speaker", "feet": "rubber", "plug, straight": "cable",
              "screws, board": "metal", "screws, base": "metal", "screws, speaker": "metal",
              "inserts, board": "brass", "inserts, base": "brass", "inserts, speaker": "brass"}
    for name, c in colour.items():
        add(name, mesh_of(shapes[name]), c)
    return s


# ---------------------------------------------------------------------- ray tracer
def look(eye, target, width, height, fov):
    eye, target = np.array(eye, float), np.array(target, float)
    f = target - eye
    f /= np.linalg.norm(f)
    r = np.cross(f, (0, 0, 1.0))
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    t = math.tan(math.radians(fov) / 2)
    x, y = np.meshgrid((np.arange(width) + 0.5) / width * 2 - 1, 1 - (np.arange(height) + 0.5) / height * 2)
    d = f + (x[..., None] * t * width / height) * r + (y[..., None] * t) * u
    d = d.reshape(-1, 3)
    return eye, d / np.linalg.norm(d, axis=1)[:, None]


def around(n: np.ndarray, rng, spread: float = 1.0) -> np.ndarray:
    """One direction per normal, cosine-weighted."""
    v = rng.normal(size=n.shape)
    v /= np.linalg.norm(v, axis=1)[:, None]
    d = n * (1.0001 / spread) + v
    return d / np.linalg.norm(d, axis=1)[:, None]


def render(scene: Scene, name: str, eye, target, size=(1600, 1200), fov=24.0, ground=True, samples=12, draft=False,
           light=(-0.45, -0.55, 0.9), back="paper", labels=(), lamp: float = 0.0) -> None:
    size = (size[0] * 3 // 4, size[1] * 3 // 4)
    if draft:
        size, samples = (size[0] * 2 // 3, size[1] * 2 // 3), 10
    scale = 1 if draft else 2
    w, h = size[0] * scale, size[1] * scale
    s = scene
    z0 = min(m.bounds[0][2] for m in s.meshes)
    if ground:
        s = scene.only()
        floor = trimesh.creation.box((6000, 6000, 1))
        floor.apply_translation((45, 95, z0 - 0.5))
        s.add("ground", floor, "table")
    mesh = trimesh.util.concatenate([trimesh.Trimesh(m.vertices, m.faces, process=False) for m in s.meshes])
    col = np.concatenate([np.tile(COLOURS[c][0], (len(m.faces), 1)) for m, c in zip(s.meshes, s.colours)])
    gloss = np.concatenate([np.full(len(m.faces), COLOURS[c][1]) for m, c in zip(s.meshes, s.colours)])
    glow = np.concatenate([np.full(len(m.faces), 0.55 if c in ("picture", "red dot") else 0.0) for m, c in zip(s.meshes, s.colours)])
    caster = trimesh.ray.ray_pyembree.RayMeshIntersector(mesh)
    normals = mesh.face_normals
    rng = np.random.default_rng(1)
    light = np.array(light, float) / np.linalg.norm(light)
    paper = np.array(COLOURS[back][0])
    image = np.zeros((w * h, 3), np.float32)
    origin, dirs = look(eye, target, w, h, fov)
    step = 400_000
    for a in range(0, w * h, step):
        d = dirs[a:a + step]
        o = np.broadcast_to(origin, d.shape)
        tri = caster.intersects_first(o, d)
        hit = tri >= 0
        out = np.tile(paper, (len(d), 1))
        if hit.any():
            t, dd, oo = tri[hit], d[hit], o[hit]
            n = normals[t]
            n = np.where(((n * dd).sum(1) > 0)[:, None], -n, n)
            q0 = mesh.triangles[t][:, 0]
            dist = ((q0 - oo) * n).sum(1) / np.minimum((dd * n).sum(1), -1e-9)
            p = oo + dd * dist[:, None] + n * 0.02
            sky, sun = np.zeros(len(p)), np.zeros(len(p))
            for _ in range(samples):
                r = around(n, rng)
                free = ~caster.intersects_any(p, r)
                sky += free * (0.55 + 0.45 * np.clip(r[:, 2], 0, 1))
                l = light + rng.normal(size=p.shape) * 0.09
                l /= np.linalg.norm(l, axis=1)[:, None]
                c = (n * l).sum(1)
                sun += np.where(c > 0, c, 0) * ~caster.intersects_any(p, l)
            sky, sun = sky / samples, sun / samples
            base = col[t]
            rgb = base * (0.70 * sky + 0.62 * sun + 0.05 + lamp * np.clip(-(dd * n).sum(1), 0, 1))[:, None]
            rgb = np.where(glow[t][:, None] > 0, base * (0.62 + 0.38 * sky)[:, None], rgb)
            # shine: one mirror ray against a soft bright sky
            m = dd - 2 * (dd * n).sum(1)[:, None] * n
            mm = around(m, rng, 0.05)
            free = ~caster.intersects_any(p, mm)
            fres = 0.04 + 0.96 * (1 - np.clip(-(dd * n).sum(1), 0, 1)) ** 5
            rgb += (gloss[t] * (0.35 + 0.65 * fres) * free * np.clip(mm[:, 2], 0, 1) ** 2 * 0.35)[:, None]
            if ground:                                            # the table fades into the paper
                far = np.linalg.norm(p[:, :2] - (45, 95), axis=1)
                k = np.clip((far - 260) / 700, 0, 1)[:, None] * (np.array(t) >= len(mesh.faces) - 12)[:, None]
                rgb = rgb * (1 - k) + paper * k
            out[hit] = rgb
        image[a:a + step] = out
    image = np.clip(image, 0, 1) ** (1 / 1.12)
    im = Image.fromarray((image.reshape(h, w, 3) * 255).astype(np.uint8)).resize(size, Image.LANCZOS)
    if labels:
        annotate(im, labels, eye, target, fov, draft)
    PICTURES.mkdir(exist_ok=True)
    im = im.point(lambda v: min(255, (v + 2) // 4 * 4))           # 64 steps per colour: smaller files. A palette would lose the key colours
    im.save(PICTURES / f"{name}.png", optimize=True)
    print(f"pictures/{name}.png")


def annotate(im: Image.Image, labels, eye, target, fov: float, draft: bool) -> None:
    """Text with a line to a point of the model. labels: (text, point in the table frame, x and y of the text in the picture 0..1)."""
    w, h = im.size
    draw = ImageDraw.Draw(im)
    font = ImageFont.truetype("DejaVuSans.ttf", 11 if draft else 17)
    eye, target = np.array(eye, float), np.array(target, float)
    f = (target - eye) / np.linalg.norm(target - eye)
    r = np.cross(f, (0, 0, 1.0))
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    t = math.tan(math.radians(fov) / 2)
    for text, p, (lx, ly) in labels:
        d = np.array(p, float) - eye
        px = ((d @ r) / (d @ f) / (t * w / h) + 1) / 2 * w
        py = (1 - (d @ u) / (d @ f) / t) / 2 * h
        tx, ty = lx * w, ly * h
        box = draw.textbbox((tx, ty), text, font=font, anchor="mm")
        ex = box[2] + 5 if px > box[2] else (box[0] - 5 if px < box[0] else tx)
        ey = ty if ex != tx else (box[3] + 4 if py > ty else box[1] - 4)
        draw.line((ex, ey, px, py), fill=(60, 60, 60), width=1 if draft else 2)
        k = 2 if draft else 4
        draw.ellipse((px - k, py - k, px + k, py + k), fill=(200, 60, 30))
        draw.text((tx, ty), text, fill=(25, 25, 25), font=font, anchor="mm")


def main() -> None:
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    draft = "--draft" in sys.argv
    full = whole_scene()
    mid = (45, 95, 28)
    wanted = args or ["hero", "customer", "top", "side", "underside", "exploded", "section-length", "section-keypad", "section-speaker", "bay"]
    for name in wanted:
        VIEWS[name](full, name, mid, draft)


def v_hero(s, name, mid, draft):
    render(s, name, (-190, -370, 330), (45, 88, 22), fov=27, draft=draft)


def v_customer(s, name, mid, draft):
    render(s, name, (250, 520, 420), (45, 100, 26), fov=25, light=(0.5, 0.7, 0.9), draft=draft)


def v_top(s, name, mid, draft):
    a = math.radians(C.TILT)
    n = np.array([0, -math.sin(a), math.cos(a)])
    c = np.array([45, *C.table_point(101, C.FACE_Z)])
    render(s, name, c + n * 640 + (0.01, 0, 0), c, size=(1000, 1600), fov=21, draft=draft)


def v_side(s, name, mid, draft):
    render(s, name, (-900, 96, 34), (45, 96, 34), size=(1600, 900), fov=11, draft=draft)


def v_underside(s, name, mid, draft):
    render(s, name, (-150, -170, -330), (45, 92, 10), fov=30, ground=False, light=(-0.5, -0.5, -0.9), draft=draft)


def v_exploded(s, name, mid, draft):
    up_ = {n: (0, 0, 0) for n in s.names}
    a = math.radians(C.TILT)
    nrm = np.array([0, -math.sin(a), math.cos(a)])
    for n in ("window", "picture", "code", "amount", "led"):
        up_[n] = nrm * 205
    up_["body"] = nrm * 130
    for n in s.names:
        if n.startswith("key ") or n == "legends":
            up_[n] = nrm * 62
    up_["panel"] = up_["panel pins"] = nrm * 66
    up_["screws, board"] = -nrm * 14
    up_["inserts, board"] = nrm * 130
    up_["inserts, base"] = nrm * 130
    up_["speaker"] = (0, 0, -52)
    up_["screws, speaker"] = (0, 0, -28)
    for n in ("base", "inserts, speaker"):
        up_[n] = (0, 0, -100)
    up_["feet"], up_["screws, base"] = (0, 0, -122), (0, 0, -122)
    e = s.only("plug, straight").moved(up_)
    labels = [("Window, 1.5 mm polycarbonate", np.array([10, *C.table_point(150, C.FACE_Z)]) + nrm * 205, (0.17, 0.13)),
              ("Body, printed", np.array([0, *C.table_point(60, 5)]) + nrm * 130, (0.12, 0.36)),
              ("Key tops, display", np.array([12, *C.table_point(28, 10)]) + nrm * 62, (0.12, 0.52)),
              ("Main board", np.array([0, *C.table_point(40, 0)]), (0.12, 0.64)),
              ("Speaker", (14, 105, -46), (0.88, 0.70)),
              ("Base, printed", (-0, 60, -102), (0.12, 0.84)),
              ("Feet, screws", (76, 5, -130), (0.80, 0.94))]
    render(e, name, (-420, -640, 330), (45, 78, 42), size=(1500, 1800), fov=30, ground=False, labels=labels, draft=draft)


def v_section_length(s, name, mid, draft):
    x = C.USB_X
    c = s.cut((x, 0, 0), (1, 0, 0))
    render(c, name, (1000, 96, 60), (45, 96, 32), size=(1800, 900), fov=12.5, light=(0.9, -0.3, 0.6), draft=draft, lamp=0.35,
           labels=[("Drip channels", (x, *C.table_point(-2, 7.5)), (0.09, 0.42)), ("Posts take the key force", (x, *C.table_point(47, -7)), (0.20, 0.93)),
                   ("Window", (x, *C.table_point(92, 8.3)), (0.34, 0.27)), ("Display", (x, *C.table_point(118, 3.2)), (0.42, 0.16)),
                   ("Speaker fires down", (x, C.SPEAKER_Y - 12, -1.5), (0.50, 0.93)), ("Strut behind the USB socket", (x, 169, 20), (0.77, 0.93)),
                   ("USB socket", (x, *C.table_point(175, 1.5)), (0.60, 0.07)), ("Roof over the plug", (x, *C.table_point(197, 7.5)), (0.86, 0.05))])


def v_section_keypad(s, name, mid, draft):
    a = math.radians(C.TILT)
    row = C.up(C.KEY_Y[1])
    p = (0, *C.table_point(row, 0))
    c = s.cut(p, (0, -math.cos(a), -math.sin(a)))
    eye = np.array([45, *C.table_point(row, -2)]) + np.array([0, -math.cos(a), -math.sin(a)]) * 600 + np.array([0, -math.sin(a), math.cos(a)]) * 60
    render(c, name, eye, (45, *C.table_point(row, -4)), size=(1800, 800), fov=6.6, ground=False, light=(-0.3, -0.9, 0.7), draft=draft, lamp=0.35)


def v_section_speaker(s, name, mid, draft):
    c = s.cut((0, C.SPEAKER_Y, 0), (0, -1, 0))
    render(c, name, (45, -500, 70), (45, C.SPEAKER_Y, 24), size=(1600, 1100), fov=10.5, light=(-0.3, -0.9, 0.7), draft=draft, lamp=0.35)


def v_bay(s, name, mid, draft):
    render(s, name, (110, 420, 120), (46, 180, 50), size=(1400, 1100), fov=20, light=(0.4, 0.9, 0.7), draft=draft)


VIEWS = {"hero": v_hero, "customer": v_customer, "top": v_top, "side": v_side, "underside": v_underside, "exploded": v_exploded,
         "section-length": v_section_length, "section-keypad": v_section_keypad, "section-speaker": v_section_speaker, "bay": v_bay}

if __name__ == "__main__":
    main()
