#!/usr/bin/env python3
"""Builds the main board (outline, stack-up, rules, keep-outs, placement, labels) from the schematic netlist and placement.csv.

    python3 tools/lay_build.py [target folder]        default: ../kicad

Needs KiCad 10 with its Python module. The output is the same on every run with the same input.
No tracks: the only copper besides the pads is the ground plane on layer 2.
"""

from __future__ import annotations

import json
import math
import re
import sys
import tempfile
from pathlib import Path

import pcbnew

import lay_copper as C
import lay_data as D

MM = pcbnew.FromMM
OWN_LIB = "soundbox-layout"


def pt(x: float, y: float) -> pcbnew.VECTOR2I:
    return pcbnew.VECTOR2I(MM(round(x + D.PAGE[0], 4)), MM(round(y + D.PAGE[1], 4)))


def xy(p: pcbnew.VECTOR2I) -> tuple[float, float]:
    return p.x / 1e6 - D.PAGE[0], p.y / 1e6 - D.PAGE[1]


# ---------------------------------------------------------------- own footprints: screw hole and fiducial
def write_own_lib(folder: Path) -> None:
    folder.mkdir(parents=True, exist_ok=True)
    head = '(footprint "{n}"\n\t(version 20260206)\n\t(generator "lay_build")\n\t(layer "F.Cu")\n\t(descr "{d}")\n\t(attr {a})\n'
    screw = head.format(n="Screw_M3", d="Hole 3.2 mm for an M3 screw, no copper; free circle 7.0 mm for head, washer and post",
                        a="exclude_from_pos_files exclude_from_bom")
    screw += (f'\t(fp_circle (center 0 0) (end {D.SCREW_FREE / 2} 0) (stroke (width 0.05) (type solid)) (fill no) (layer "F.CrtYd"))\n'
              f'\t(fp_circle (center 0 0) (end {D.SCREW_FREE / 2} 0) (stroke (width 0.05) (type solid)) (fill no) (layer "B.CrtYd"))\n'
              f'\t(fp_circle (center 0 0) (end {D.SCREW_FREE / 2 - 0.1} 0) (stroke (width 0.15) (type solid)) (fill no) (layer "F.SilkS"))\n'
              f'\t(fp_circle (center 0 0) (end {D.SCREW_FREE / 2 - 0.1} 0) (stroke (width 0.15) (type solid)) (fill no) (layer "B.SilkS"))\n'
              f'\t(pad "" np_thru_hole circle (at 0 0) (size {D.SCREW_D} {D.SCREW_D}) (drill {D.SCREW_D}) (layers "*.Cu" "*.Mask"))\n)\n')
    (folder / "Screw_M3.kicad_mod").write_text(screw, encoding="utf-8")
    for kind in ("glob", "loc"):
        f = head.format(n=f"Fiducial_1mm_{kind}", d="Copper 1.0 mm, mask opening 2.0 mm", a="smd exclude_from_pos_files exclude_from_bom")
        f += ('\t(fp_circle (center 0 0) (end 1.25 0) (stroke (width 0.05) (type solid)) (fill no) (layer "F.CrtYd"))\n'
              '\t(pad "" smd circle (at 0 0) (size 1 1) (property pad_prop_fiducial_' + kind + ') (layers "F.Cu" "F.Mask")'
              ' (solder_mask_margin 0.5) (clearance 0.5))\n)\n')
        (folder / f"Fiducial_1mm_{kind}.kicad_mod").write_text(f, encoding="utf-8")


# ---------------------------------------------------------------- drawing helpers
def line(board, layer: int, a: tuple, b: tuple, w: float) -> None:
    s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(pt(*a))
    s.SetEnd(pt(*b))
    s.SetLayer(layer)
    s.SetWidth(MM(w))
    board.Add(s)


def rect(board, layer: int, box: tuple, w: float) -> None:
    x0, y0, x1, y1 = box
    for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
        line(board, layer, a, b, w)


def circle(board, layer: int, c: tuple, r: float, w: float) -> None:
    s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_CIRCLE)
    s.SetCenter(pt(*c))
    s.SetEnd(pt(c[0] + r, c[1]))
    s.SetLayer(layer)
    s.SetWidth(MM(w))
    board.Add(s)


def outline(board) -> None:
    """Outer corners rounded with CORNER, the inner corner of the cut-out with CUT_R."""
    pts = D.OUTLINE
    n = len(pts)
    ends = []
    for i, p in enumerate(pts):
        a, b = pts[i - 1], pts[(i + 1) % n]
        inner = p == (D.CUT_X, D.CUT_Y)
        r = D.CUT_R if inner else D.CORNER
        ua = ((a[0] - p[0]) / math.dist(a, p), (a[1] - p[1]) / math.dist(a, p))
        ub = ((b[0] - p[0]) / math.dist(b, p), (b[1] - p[1]) / math.dist(b, p))
        s, e = (p[0] + ua[0] * r, p[1] + ua[1] * r), (p[0] + ub[0] * r, p[1] + ub[1] * r)
        c = (p[0] + (ua[0] + ub[0]) * r, p[1] + (ua[1] + ub[1]) * r)
        k = r / math.dist(c, p)
        m = (c[0] + (p[0] - c[0]) * k, c[1] + (p[1] - c[1]) * k)
        ends.append((s, m, e))
    for i, (s, m, e) in enumerate(ends):
        arc = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_ARC)
        arc.SetArcGeometry(pt(*s), pt(*m), pt(*e))
        arc.SetLayer(pcbnew.Edge_Cuts)
        arc.SetWidth(MM(0.05))
        board.Add(arc)
        line(board, pcbnew.Edge_Cuts, e, ends[(i + 1) % n][0], 0.05)


def area(board, name: str, points: list[tuple], layers: list[int], tracks=False, vias=False, pads=False, copper=False, footprints=False) -> None:
    """Rule area. An argument set to True forbids that item."""
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    z.SetZoneName(name)
    ls = pcbnew.LSET()
    for la in layers:
        ls.AddLayer(la)
    z.SetLayerSet(ls)
    z.SetDoNotAllowTracks(tracks)
    z.SetDoNotAllowVias(vias)
    z.SetDoNotAllowPads(pads)
    z.SetDoNotAllowZoneFills(copper)
    z.SetDoNotAllowFootprints(footprints)
    o = z.Outline()
    o.NewOutline()
    for p in points:
        o.Append(pt(*p))
    board.Add(z)


def box_points(b: tuple) -> list[tuple]:
    return [(b[0], b[1]), (b[2], b[1]), (b[2], b[3]), (b[0], b[3])]


def ring_points(c: tuple, d: float, n: int = 32) -> list[tuple]:
    r = d / 2 / math.cos(math.pi / n)
    return [(c[0] + r * math.cos(2 * math.pi * i / n), c[1] + r * math.sin(2 * math.pi * i / n)) for i in range(n)]


def text(board, layer: int, s: str, x: float, y: float, size: float = 1.0, rot: float = 0.0, just: str = "c", w: float | None = None):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(s)
    t.SetPosition(pt(x, y))
    t.SetLayer(layer)
    t.SetTextSize(pcbnew.VECTOR2I(MM(size), MM(size)))
    t.SetTextThickness(MM(w if w else max(D.RULE["text_line"], round(size * 0.15, 3))))
    back = layer in (pcbnew.B_SilkS, pcbnew.B_Fab)
    t.SetMirrored(back)
    t.SetTextAngle(pcbnew.EDA_ANGLE(rot, pcbnew.DEGREES_T))
    t.SetHorizJustify({"c": pcbnew.GR_TEXT_H_ALIGN_CENTER, "l": pcbnew.GR_TEXT_H_ALIGN_LEFT, "r": pcbnew.GR_TEXT_H_ALIGN_RIGHT}[just])
    board.Add(t)
    return t


# ---------------------------------------------------------------- silkscreen names
def boxes_of(item) -> tuple:
    b = item.GetBoundingBox()
    return b.GetLeft() / 1e6 - D.PAGE[0], b.GetTop() / 1e6 - D.PAGE[1], b.GetRight() / 1e6 - D.PAGE[0], b.GetBottom() / 1e6 - D.PAGE[1]


def courtyard(fp, back: bool = False) -> tuple:
    """Bounding box of the courtyard, without the free zone of the antenna."""
    if str(fp.GetFPIDAsString()).endswith("ESP32-S3-WROOM-1"):
        if back != fp.IsFlipped():
            return ()
        x, y = xy(fp.GetPosition())
        return x - 9.75, y - D.MODULE_L / 2 - 0.25, x + 9.75, y + 13.45
    poly = fp.GetCourtyard(pcbnew.B_CrtYd if back else pcbnew.F_CrtYd)
    if poly.OutlineCount() == 0:
        return ()
    b = poly.BBox()
    return b.GetLeft() / 1e6 - D.PAGE[0], b.GetTop() / 1e6 - D.PAGE[1], b.GetRight() / 1e6 - D.PAGE[0], b.GetBottom() / 1e6 - D.PAGE[1]


def hits(b: tuple, others: list[tuple], gap: float) -> bool:
    return any(b[0] < o[2] + gap and b[2] > o[0] - gap and b[1] < o[3] + gap and b[3] > o[1] - gap for o in others)


def label_parts(board, places: dict[str, D.Place], nets: dict[str, str], blocked: dict[str, list[tuple]]) -> list[str]:
    """Puts every reference (and the net name of every test pad) on the silkscreen where it covers nothing. Returns what found no room."""
    taken = {"F": list(blocked["F"]), "B": list(blocked["B"])}
    parts_at: dict[str, dict[str, tuple]] = {"F": {}, "B": {}}
    for fp in board.GetFootprints():
        for side, back in (("F", False), ("B", True)):
            c = courtyard(fp, back)
            if c:
                taken[side].append(c)
                parts_at[side][fp.GetReference()] = c
        for p in fp.Pads():
            b = boxes_of(p)
            through = p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH          # vias under mask do not count
            for side, la in (("F", pcbnew.F_Mask), ("B", pcbnew.B_Mask)):
                if p.IsOnLayer(la) or through:
                    taken[side].append(b)
    failed = []
    for ref in sorted(places, key=lambda r: (re.sub(r"\d", "", r) == "TP", places[r].block != "fixture", r not in ("U6", "R102"), r)):       # these two have the least room around them
        fp = board.FindFootprintByReference(ref)
        if fp is None:
            continue
        back = fp.IsFlipped()
        side = "B" if back else "F"
        layer = pcbnew.B_SilkS if back else pcbnew.F_SilkS
        r = fp.Reference()
        r.SetLayer(pcbnew.B_Fab if back else pcbnew.F_Fab)
        r.SetTextSize(pcbnew.VECTOR2I(MM(0.6), MM(0.6)))
        r.SetTextThickness(MM(0.1))
        r.SetPosition(fp.GetPosition())
        r.SetVisible(True)
        label = ref
        if ref.startswith("TP"):
            net = D.short(nets[ref])
            label = D.PAD_TEXT.get(net, net)
        c = courtyard(fp, back)
        cx, cy = (c[0] + c[2]) / 2, (c[1] + c[3]) / 2
        t = text(board, layer, label, cx, cy)
        b = boxes_of(t)
        w, h = b[2] - b[0], 1.2                         # 1.0 mm letters with a 0.15 mm line, none with a tail below the line
        g = 0.12
        spots = []
        for d in (0.0, 0.5, 1.0, 1.6, 2.4, 3.2):
            for k in (0.0, -0.35, 0.35, -0.7, 0.7, -1.0, 1.0):
                sx, sy = cx + k * (c[2] - c[0]) / 2, cy + k * (c[3] - c[1]) / 2
                spots += [(sx, c[1] - g - h / 2 - d, 0), (sx, c[3] + g + h / 2 + d, 0), (c[0] - g - w / 2 - d, sy, 0), (c[2] + g + w / 2 + d, sy, 0),
                          (c[0] - g - h / 2 - d, sy, 90), (c[2] + g + h / 2 + d, sy, 90)]
            spots += [(cx, c[1] - g - w / 2 - d, 90), (cx, c[3] + g + w / 2 + d, 90)]
        if places[ref].block == "fixture":               # one row: all names the same way
            spots = [(cx, c[3] + g + w / 2, 90)]
        elif label.startswith("KEY_"):
            spots = [(cx, c[1] - g - w / 2, 90)]
        elif ref.startswith("SW"):                       # always below the key, or SW1 could be read as the name of SW5
            spots = [(cx, c[3] + g + h / 2, 0)]
        elif back or c[2] - c[0] > c[3] - c[1] + 0.5:      # beside the part first: pads on the back and lying parts in a column
            spots = [spots[2], spots[3], *spots]
        for x, y, rot in spots:
            hw, hh = (w / 2, h / 2) if rot == 0 else (h / 2, w / 2)
            bb = (x - hw, y - hh, x + hw, y + hh)
            on_board = bb[0] > 0.6 and bb[2] < D.W - 0.6 and bb[3] < D.H - 0.6 and bb[1] > (0.6 if bb[2] < D.CUT_X - 0.6 else D.CUT_Y + 0.6)
            own = D.box_gap(bb, c)
            clear = all(own + 0.05 < D.box_gap(bb, o) for r2, o in parts_at[side].items()       # nearest to its own part
                        if r2 != ref and (ref[0] != "U" or r2[0] == "U"))                                 # an IC only against other ICs
            if on_board and clear and not hits(bb, taken[side], 0.1):
                t.SetPosition(pt(x, y))
                t.SetTextAngle(pcbnew.EDA_ANGLE(rot, pcbnew.DEGREES_T))
                taken[side].append(bb)
                break
        else:
            board.Remove(t)
            failed.append(ref)
    return failed


# ---------------------------------------------------------------- project file and rules
def project_file(target: Path, template: dict, nets: list[str], sch_pro: dict) -> None:
    ds = template["board"]["design_settings"]
    R = D.RULE
    ds["rules"].update({
        "min_clearance": R["pair_gap"], "min_track_width": R["pair_track"], "min_copper_edge_clearance": R["edge"], "min_hole_clearance": R["hole_copper"],
        "min_hole_to_hole": R["hole_hole"], "min_via_annular_width": R["ring"], "min_via_diameter": 0.6, "min_through_hole_diameter": 0.2,
        "min_text_height": R["text"], "min_text_thickness": R["text_line"], "min_silk_clearance": 0.0, "min_connection": R["pair_track"],
        "solder_mask_to_copper_clearance": 0.0, "min_resolved_spokes": 2})
    sev = ds["rule_severities"]
    for k in sev:
        if sev[k] == "warning":
            sev[k] = "error"
    sev["missing_courtyard"] = "error"
    sev["footprint_type_mismatch"] = "error"
    ds["track_widths"] = [0.0, 0.2, 0.3, 0.4, 0.5, 0.8, 1.0, 1.5]
    ds["via_dimensions"] = [{"diameter": 0.0, "drill": 0.0}, {"diameter": R["via"], "drill": R["drill"]}, {"diameter": 0.9, "drill": 0.4}]
    ds["diff_pair_dimensions"] = [{"gap": 0.0, "via_gap": 0.0, "width": 0.0}, {"gap": R["pair_gap"], "via_gap": 0.25, "width": R["pair_track"]}]
    ds["defaults"].update({"silk_text_thickness": R["text_line"], "silk_line_width": 0.15})
    base = template["net_settings"]["classes"][0]
    base.update({"clearance": R["clearance"], "track_width": R["track"], "via_diameter": R["via"], "via_drill": R["drill"]})
    classes, patterns = [base], []
    known = {D.short(n): n for n in nets}
    for i, (name, (track, clear, via, drill, members)) in enumerate(D.CLASSES.items()):
        c = dict(base, name=name, track_width=track, clearance=clear, via_diameter=via, via_drill=drill, priority=i)
        if name == "usb":
            c.update({"diff_pair_width": R["pair_track"], "diff_pair_gap": R["pair_gap"]})
        classes.append(c)
        patterns += [{"netclass": name, "pattern": known[m]} for m in members if m in known]
    template["net_settings"]["classes"] = classes
    template["net_settings"]["netclass_patterns"] = patterns
    out = dict(sch_pro)                                 # the schematic half stays as the schematic scripts wrote it
    for k in ("board", "boards", "net_settings", "pcbnew", "component_class_settings", "cvpcb", "libraries", "tuning_profiles"):
        if k in template:
            out[k] = template[k]
    (target / f"{D.NAME}.kicad_pro").write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")


def rules_file(target: Path) -> None:
    R = D.RULE
    (target / f"{D.NAME}.kicad_dru").write_text(f"""(version 1)
# Written by lay_build.py. Numbers: fabrication.md.

(rule "J1: the maker's land pattern has 0.19 mm between the pegs and the outer pads"
	(condition "A.memberOfFootprint('J1') && B.memberOfFootprint('J1')")
	(constraint hole_clearance (min 0.19mm)))

(rule "U1: the corner mark of the module stands on the edge of the cut-out, the mill takes its tip"
	(condition "A.memberOfFootprint('U1')")
	(constraint silk_clearance (min -1mm)))

(rule "thin tracks only for the USB pair"
	(condition "A.Type == 'Track' && A.NetClass != 'usb'")
	(constraint track_width (min {R['track']}mm)))

(rule "vias placed by hand: ring as for a tool 0.1 mm over the finished hole"
	(condition "A.Type == 'Via'")
	(constraint via_diameter (min {R['via']}mm)))
""", encoding="utf-8")


def stackup_text() -> str:
    rows = ['(layer "F.SilkS" (type "Top Silk Screen"))', '(layer "F.Paste" (type "Top Solder Paste"))',
            '(layer "F.Mask" (type "Top Solder Mask") (color "Green") (thickness 0.01))']
    for name, kind, t in D.STACK:
        extra = "" if kind == "copper" else f' (material "{"2116" if kind == "prepreg" else "FR4"}") (epsilon_r {D.ER}) (loss_tangent 0.02)'
        rows.append(f'(layer "{name}" (type "{kind}") (thickness {t}){extra})')
    rows += ['(layer "B.Mask" (type "Bottom Solder Mask") (color "Green") (thickness 0.01))', '(layer "B.Paste" (type "Bottom Solder Paste"))',
             '(layer "B.SilkS" (type "Bottom Silk Screen"))', '(copper_finish "ENIG")', "(dielectric_constraints yes)"]
    return "(stackup " + " ".join(rows) + ")"


# ---------------------------------------------------------------- the board
def build(target: Path = D.KICAD, table: Path = D.TABLE, netlist: Path = D.NETLIST, copper: list[Path] | None = None) -> dict:
    parts, places = D.read_netlist(netlist), D.read_table(table)
    missing = sorted(set(parts) - set(places))
    if missing:
        raise SystemExit(f"no position in {table.name} for: {' '.join(missing)}")
    unused = sorted(set(places) - set(parts))
    target.mkdir(parents=True, exist_ok=True)
    pretty = target / f"{OWN_LIB}.pretty"
    write_own_lib(pretty)
    in_place = (target / "soundbox.pretty").is_dir()
    sch_uri = "${KIPRJMOD}/soundbox.pretty" if in_place else "${KIPRJMOD}/../../schematic/kicad/soundbox.pretty"
    (target / "fp-lib-table").write_text(
        '(fp_lib_table\n\t(version 7)\n'
        f'\t(lib (name "soundbox") (type "KiCad") (uri "{sch_uri}") (options "") (descr "Main board footprints, written by schematic/tools/"))\n'
        f'\t(lib (name "{OWN_LIB}") (type "KiCad") (uri "${{KIPRJMOD}}/{OWN_LIB}.pretty") (options "") (descr "Screw hole and fiducial, written by layout/tools/"))\n)\n',
        encoding="utf-8")
    file = target / f"{D.NAME}.kicad_pcb"
    with tempfile.TemporaryDirectory() as tmp:
        first = Path(tmp) / f"{D.NAME}.kicad_pcb"
        pcbnew.KIID.SeedGenerator(20261225)
        board = pcbnew.NewBoard(str(first))
        board.SetCopperLayerCount(4)
        ds = board.GetDesignSettings()
        ds.SetBoardThickness(MM(D.THICKNESS))
        ds.m_CopperEdgeClearance = MM(D.RULE["edge"])
        board.SetLayerType(pcbnew.In1_Cu, pcbnew.LT_POWER)
        board.SetLayerType(pcbnew.In2_Cu, pcbnew.LT_MIXED)
        ds.SetAuxOrigin(pt(0, D.H))          # files for the board maker start at the lower left corner
        ds.SetGridOrigin(pt(0, 0))
        tb = board.GetTitleBlock()
        tb.SetTitle("Main board")
        tb.SetCompany("UPI soundbox, main board")
        tb.SetRevision("A draft")
        tb.SetDate("2026-12-25")
        tb.SetComment(0, "See hardware/main-board/layout/floorplan.md and routing.md")

        outline(board)
        nets: dict[str, pcbnew.NETINFO_ITEM] = {}
        for name in sorted({n for p in parts.values() for n in p.pins.values()}):
            nets[name] = pcbnew.NETINFO_ITEM(board, name)
            board.Add(nets[name])
        io = pcbnew.PCB_IO_KICAD_SEXPR()
        fp_lib = target / "soundbox.pretty" if in_place else D.SCH_PRETTY
        for ref in sorted(parts, key=lambda r: (re.sub(r"\d", "", r), int(re.sub(r"\D", "", r)))):
            part, place = parts[ref], places[ref]
            lib, name = part.footprint.split(":")
            fp = io.FootprintLoad(str(fp_lib), name)
            if fp is None:
                raise SystemExit(f"{ref}: footprint {part.footprint} not found")
            fp.SetFPID(pcbnew.LIB_ID(lib, name))
            board.Add(fp)
            fp.SetReference(ref)
            fp.SetValue(part.value)
            fp.Value().SetVisible(False)
            for k, v in part.fields.items():
                fp.SetField(k, v)
            for f in fp.GetFields():
                if f.GetName() not in ("Reference",):
                    f.SetVisible(False)
            fp.SetPath(pcbnew.KIID_PATH(part.path))
            fp.SetSheetname("/" + part.sheetname + "/" if part.sheetname else "/")
            fp.SetSheetfile(part.sheetfile)
            if "exclude_from_bom" in part.attrs:
                fp.SetExcludedFromBOM(True)
            if "exclude_from_pos_files" in part.attrs:
                fp.SetExcludedFromPosFiles(True)
            for g in fp.GraphicalItems():                  # board maker: silkscreen text at least 1.0 mm high
                if g.GetClass() == "PCB_TEXT" and g.GetLayer() == pcbnew.F_SilkS and g.GetTextHeight() < MM(D.RULE["text"]):
                    g.SetTextSize(pcbnew.VECTOR2I(MM(D.RULE["text"]), MM(D.RULE["text"])))
                    g.SetTextThickness(MM(D.RULE["text_line"]))
            fp.SetPosition(pt(place.x, place.y))
            if place.side == "B":
                fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
            fp.SetOrientationDegrees(place.rot)
            for pad in fp.Pads():
                n = part.pins.get(pad.GetNumber())
                if n:
                    pad.SetNet(nets[n])

        for ref, (x, y) in D.SCREWS.items():
            add_own(board, io, pretty, "Screw_M3", ref, x, y)
        for ref, (x, y, kind) in D.FIDUCIALS.items():
            add_own(board, io, pretty, "Fiducial_1mm_" + ("glob" if kind == "global" else "loc"), ref, x, y)

        shapes = keepouts(board, places)
        blocked = markings(board, places, shapes)
        pad_net = {r: next(iter(p.pins.values()), "") for r, p in parts.items()}
        failed = label_parts(board, {r: places[r] for r in parts}, pad_net, blocked)
        ground(board, nets["GND"])
        laid = C.lay(board, {D.short(n): i for n, i in nets.items()}, C.files() if copper is None else copper, pt)
        pcbnew.SaveBoard(str(first), board)
        template = json.loads(first.with_suffix(".kicad_pro").read_text(encoding="utf-8"))
        raw = first.read_text(encoding="utf-8")
        raw = raw.replace("(setup\n", "(setup\n\t\t" + stackup_text() + "\n", 1)
        raw = raw.replace('(paper "A4")', '(paper "A3")', 1)
        file.write_text(raw, encoding="utf-8")
    sch_pro = json.loads((D.SCH_KICAD / f"{D.NAME}.kicad_pro").read_text(encoding="utf-8"))
    project_file(target, template, list(nets), sch_pro)
    rules_file(target)
    # second pass with the project beside it: settle the stack-up text and fill the plane with the final rules
    board = pcbnew.LoadBoard(str(file))
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(str(file), board, True)
    file.with_suffix(".kicad_prl").unlink(missing_ok=True)
    return {"parts": len(parts), "unused": unused, "no_silk": failed, "file": file, "laid": laid}


def add_own(board, io, pretty: Path, name: str, ref: str, x: float, y: float) -> None:
    fp = io.FootprintLoad(str(pretty), name)
    fp.SetFPID(pcbnew.LIB_ID(OWN_LIB, name))
    board.Add(fp)
    fp.SetReference(ref)
    fp.SetValue(name)
    fp.SetBoardOnly(True)
    for f in fp.GetFields():
        f.SetVisible(False)
    fp.SetPosition(pt(x, y))


def keepouts(board, places: dict[str, D.Place]) -> dict:
    F, B = pcbnew.F_Cu, pcbnew.B_Cu
    shapes = D.display((places["J2"].x, places["J2"].y))
    t, w, p = shapes["tail"], shapes["wide"], shapes["panel"]
    m = D.TAIL_X_TOL + 0.5
    j2_front = places["J2"].y + D.J2_REAR + D.J2_OPEN + 0.25          # open actuator
    y0 = w[1] - 1.0
    tail = [(t[0] - m, j2_front), (t[2] + m, j2_front), (t[2] + m, y0), (w[2] + m, y0), (w[2] + m, w[3] + 1.0), (t[2] + m, w[3] + 1.0),
            (t[2] + m, p[1]), (t[0] - m, p[1]), (t[0] - m, w[3] + 1.0), (w[0] - m, w[3] + 1.0), (w[0] - m, y0), (t[0] - m, y0)]
    area(board, "display tail: no parts, no pads, no vias on the front", tail, [F], vias=True, pads=True, footprints=True)
    area(board, "display: no parts, no pads on the front", box_points((p[0] - 0.5, p[1], p[2] + 0.5, p[3] + 0.5)), [F], pads=True, footprints=True)
    for ref, c in D.SCREWS.items():
        area(board, f"{ref}: screw head and post", ring_points(c, D.SCREW_FREE), [F, B], tracks=True, vias=True, pads=False, copper=True)
    for i, c in enumerate(D.POSTS):
        area(board, f"post {i + 1}: rests on the mask", ring_points(c, D.POST_FREE), [B], tracks=True, vias=True, pads=True, footprints=True)
    for fp in board.GetFootprints():
        if "TI_DQA0010A" in fp.GetFPIDAsString():
            pads = {q.GetNumber(): boxes_of(q) for q in fp.Pads()}
            a, b = sorted((pads["3"], pads["8"]))
            if a[2] < b[0]:                                            # side by side
                gap = (a[2], a[1], b[0], a[3])
            else:
                a, b = sorted((pads["3"], pads["8"]), key=lambda q: q[1])
                gap = (a[0], a[3], a[2], b[1])
            area(board, f"{fp.GetReference()}: clear between pads 3 and 8", box_points(gap), [F], tracks=True, vias=True, copper=True)
    return shapes


def markings(board, places: dict[str, D.Place], shapes: dict) -> dict[str, list[tuple]]:
    """Silkscreen that is not a part name. Returns the boxes that part names must leave free."""
    blocked = {"F": [], "B": []}
    F, B, U = pcbnew.F_SilkS, pcbnew.B_SilkS, pcbnew.Dwgs_User

    def put(side: str, s: str, x: float, y: float, size: float = 1.0, rot: float = 0.0, just: str = "c") -> None:
        t = text(board, F if side == "F" else B, s, x, y, size, rot, just)
        blocked[side].append(boxes_of(t))

    p = shapes["panel"]
    rect(board, F, p, 0.15)
    e = 0.2
    blocked["F"] += [(p[0] - e, p[1] - e, p[2] + e, p[1] + e), (p[0] - e, p[3] - e, p[2] + e, p[3] + e),
                     (p[0] - e, p[1], p[0] + e, p[3]), (p[2] - e, p[1], p[2] + e, p[3])]
    put("F", "DISPLAY, TAIL UP", 28, 46, 2.0)
    put("F", "NOTHING UNDER THE DISPLAY AND ITS TAIL", 28, 50, 1.2)
    put("F", "UPI SOUNDBOX", 72, 74, 2.0)
    put("F", "MAIN BOARD  A DRAFT", 72, 78, 1.5)
    for i, c in enumerate(D.POSTS):
        circle(board, B, c, D.POST_D / 2, 0.15)
        put("B", "POST", c[0], c[1], 1.0)
    j3 = {q.GetNumber(): xy(q.GetPosition()) for q in board.FindFootprintByReference("J3").Pads()} if board.FindFootprintByReference("J3") else {}
    if j3:
        put("B", "+", j3["1"][0] - 5.2, j3["1"][1], 1.5)
        put("B", "-", j3["2"][0] - 5.2, j3["2"][1], 1.5)
        put("B", "SPEAKER", places["J3"].x - 0.5, places["J3"].y + 6.3, 1.2)
    row = [p for p in places.values() if p.block == "fixture"]
    put("B", "PROGRAMMING", sum(p.x for p in row) / len(row), min(p.y for p in row) - 2.4)
    put("B", "3V3: MEASURE ONLY", sum(p.x for p in row) / len(row), min(p.y for p in row) + 9.6)
    put("B", "UPI SOUNDBOX MAIN BOARD  A DRAFT", 30, 88, 1.5)
    # drawing layer: antenna, plug, speaker
    a = D.antenna((places["U1"].x, places["U1"].y))
    rect(board, U, a, 0.1)
    s = D.speaker()
    rect(board, U, s, 0.1)
    circle(board, U, D.SPK_AT, D.SPK_BASKET / 2, 0.1)
    rect(board, U, shapes["tail"], 0.1)
    rect(board, U, shapes["wide"], 0.1)
    return blocked


def ground(board, net) -> None:
    """Ground on all four layers: the solid plane on layer 2, and everything that is left free on the others."""
    for name, layer in (("ground plane", pcbnew.In1_Cu), ("ground, front", pcbnew.F_Cu), ("ground, layer 3", pcbnew.In2_Cu), ("ground, back", pcbnew.B_Cu)):
        ground_area(board, net, name, layer)


def ground_area(board, net, name: str, layer: int) -> None:
    z = pcbnew.ZONE(board)
    z.SetZoneName(name)
    z.SetLayer(layer)
    z.SetNet(net)
    o = z.Outline()
    o.NewOutline()
    e = D.RULE["edge"]
    for p in [(e, e), (D.CUT_X - e, e), (D.CUT_X - e, D.CUT_Y + e), (D.W - e, D.CUT_Y + e), (D.W - e, D.H - e), (e, D.H - e)]:
        o.Append(pt(*p))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(MM(0.25))
    z.SetThermalReliefSpokeWidth(MM(0.40))
    z.SetMinThickness(MM(0.20))
    z.SetLocalClearance(MM(0.25))
    board.Add(z)


if __name__ == "__main__":
    where = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else D.KICAD
    r = build(where)
    print(f"{r['file'].name}: {r['parts']} parts placed, " + ", ".join(f"{v} {k}s" for k, v in r["laid"].items()))
    if r["unused"]:
        print("in placement.csv but not in the netlist:", " ".join(r["unused"]))
    print("names that found no room on the silkscreen:", " ".join(r["no_silk"]) or "none")
