#!/usr/bin/env python3
"""Checks the placed board against the netlist, the layout rules of design/architecture.md section 6, the heights and KiCad's own rules.

    python3 tools/lay_check.py [board folder] [--no-report]        default: ../kicad

Exit code 0 only when nothing failed. The result goes to ../output/check-results.md. Lengths in mm.
"""

from __future__ import annotations

import json
import math
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter, defaultdict
from pathlib import Path

import pcbnew

import lay_data as D
from lay_build import boxes_of, courtyard, xy
from lay_route_check import check_copper

ALLOWED_DRC: set[str] = set()
# parts that may stand on the ground plane near the antenna: the module, its supply and reset parts, its fiducial
NEAR_ANTENNA = {"U1", "C4", "C6", "C10", "R39", "U4", "FID6"}
OVER_EDGE = {"J1", "U1"}


class Checker:
    def __init__(self, folder: Path = D.KICAD, table: Path = D.TABLE, netlist: Path = D.NETLIST, drc: bool = True, copper: bool = True):
        self.folder, self.netlist, self.table = folder, netlist, table
        self.parts, self.places = D.read_netlist(netlist), D.read_table(table)
        self.board = pcbnew.LoadBoard(str(folder / f"{D.NAME}.kicad_pcb"))
        self.fps = {f.GetReference(): f for f in self.board.GetFootprints()}
        self.rows: list[tuple[str, str, str, str, bool]] = []         # group, text, measured, limit, passed
        self.lengths: list[tuple[str, int, float, float]] = []
        self.drc_counts: Counter = Counter()
        self.drc, self.with_copper = drc, copper

    # ---- helpers
    def add(self, group: str, what: str, measured, limit: str, ok: bool) -> None:
        m = f"{measured:.2f}" if isinstance(measured, float) else str(measured)
        self.rows.append((group, what, m, limit, bool(ok)))

    def most(self, group: str, what: str, value: float, limit: float) -> None:
        self.add(group, what, value, f"at most {limit:g}", value <= limit + 1e-6)

    def least(self, group: str, what: str, value: float, limit: float) -> None:
        self.add(group, what, value, f"at least {limit:g}", value >= limit - 1e-6)

    def pads(self, ref: str, net: str | None = None, num: str | None = None) -> list[tuple]:
        if ref not in self.fps:
            return []
        return [boxes_of(p) for p in self.fps[ref].Pads()
                if (net is None or D.short(p.GetNetname()) == net) and (num is None or p.GetNumber() == num)]

    def gap(self, a: list[tuple], b: list[tuple]) -> float:
        """Shortest distance between copper edges of two groups of pads."""
        return min((D.box_gap(x, y) for x in a for y in b), default=999.0)

    def at(self, ref: str) -> tuple[float, float]:
        return xy(self.fps[ref].GetPosition())

    def body(self, ref: str) -> tuple:
        """Bounding box of the part outline on the fabrication layer and its pads."""
        f = self.fps[ref]
        fab = pcbnew.B_Fab if f.IsFlipped() else pcbnew.F_Fab
        bs = [boxes_of(g) for g in f.GraphicalItems() if g.GetLayer() == fab and g.GetClass() == "PCB_SHAPE"] + [boxes_of(p) for p in f.Pads()]
        return min(b[0] for b in bs), min(b[1] for b in bs), max(b[2] for b in bs), max(b[3] for b in bs)

    def edge_gap(self, b: tuple) -> float:
        """Distance of a box from the board edge, negative when it reaches out."""
        g = min(b[0], D.W - b[2], b[1], D.H - b[3])
        cut = (D.CUT_X, -50.0, D.W + 50.0, D.CUT_Y)
        inside = b[2] > cut[0] and b[1] < cut[3]
        return min(g, -min(b[2] - cut[0], cut[3] - b[1]) if inside else D.box_gap(b, cut))

    def with_net(self, net: str, prefix: str) -> list[str]:
        return sorted(r for r, p in self.parts.items() if r.rstrip("0123456789") == prefix and net in {D.short(n) for n in p.pins.values()})

    # ---- 1 netlist
    def check_netlist(self) -> None:
        g = "Netlist"
        own = set(D.SCREWS) | set(D.FIDUCIALS)
        refs = [f.GetReference() for f in self.board.GetFootprints()]
        wrong = sorted((set(refs) - own) ^ set(self.parts)) + [r for r, n in Counter(refs).items() if n > 1]
        self.add(g, "every netlist part once on the board, nothing else", " ".join(wrong) or f"{len(self.parts)} parts", "no difference", not wrong)
        self.add(g, "screw holes and fiducials of lay_data.py present", len(own & set(refs)), str(len(own)), own <= set(refs))
        fp_wrong = [r for r, p in self.parts.items() if r in self.fps and self.fps[r].GetFPIDAsString() != p.footprint]
        self.add(g, "footprint of every part as in the netlist", " ".join(fp_wrong) or "all", "no difference", not fp_wrong)
        bad, count = [], 0
        for r, p in self.parts.items():
            if r not in self.fps:
                continue
            seen = defaultdict(set)
            for q in self.fps[r].Pads():
                if q.GetNumber():
                    seen[q.GetNumber()].add(q.GetNetname())
            for num, nets in seen.items():
                count += 1
                if nets != {p.pins.get(num, "")}:
                    bad.append(f"{r}.{num}")
            bad += [f"{r}.{n}" for n in p.pins if n not in seen]
        self.add(g, "net of every pad as in the netlist", " ".join(bad[:8]) or f"{count} pads", "no difference", not bad)
        moved = [r for r, p in self.places.items() if r in self.fps and (math.dist(self.at(r), (p.x, p.y)) > 0.001
                 or abs((self.fps[r].GetOrientationDegrees() - p.rot + 180) % 360 - 180) > 0.01 or self.fps[r].IsFlipped() != (p.side == "B"))]
        self.add(g, "every part where placement.csv puts it", " ".join(moved) or "all", "no difference", not moved)

    # ---- 2 room and edges
    def check_room(self) -> None:
        g = "Room"
        hit = []
        for side, layer in ((False, pcbnew.F_CrtYd), (True, pcbnew.B_CrtYd)):
            polys = {r: f.GetCourtyard(layer) for r, f in self.fps.items()}
            polys = {r: p for r, p in polys.items() if p.OutlineCount()}
            names = sorted(polys)
            for i, a in enumerate(names):
                for b in names[i + 1:]:
                    if polys[a].BBox().Intersects(polys[b].BBox()):
                        both = pcbnew.SHAPE_POLY_SET(polys[a])
                        both.BooleanIntersection(polys[b])
                        if both.Area() > 1e6:
                            hit.append(f"{a}/{b}")
        self.add(g, "courtyards do not overlap", " ".join(hit) or "none", "none", not hit)
        near = {r: self.edge_gap(self.body(r)) for r in self.fps if r not in OVER_EDGE and r not in D.SCREWS}
        worst = min(near, key=near.get)
        self.least(g, f"part to board edge, closest is {worst} (assembly page of the board maker)", near[worst], D.FAB["part_edge"])
        x0, y0, x1, y1 = (min(b[0] for b in self.pads("U1")), min(b[1] for b in self.pads("U1")), max(b[2] for b in self.pads("U1")), max(b[3] for b in self.pads("U1")))
        self.least(g, "module pads to board edge", self.edge_gap((x0, y0, x1, y1)), 0.7)
        self.least(g, "J1 pads to board edge", self.edge_gap((min(b[0] for b in self.pads("J1")), min(b[1] for b in self.pads("J1")),
                                                              max(b[2] for b in self.pads("J1")), max(b[3] for b in self.pads("J1")))), D.RULE["edge"])
        big = {r: self.body(r) for r, f in self.fps.items() if "GCJ_1210" in f.GetFPIDAsString() or "GCJ_1206" in f.GetFPIDAsString()}
        shell = self.pads("J1", num="SH")
        keys = [self.body(r) for r in self.fps if r.startswith("SW")]
        for r in sorted(big):
            b = big[r]
            self.least(g, f"rule 14: {r} to board edge", self.edge_gap(b), 5.0)
            self.least(g, f"rule 14: {r} to the nearest screw circle", min(math.hypot(max(b[0] - c[0], c[0] - b[2], 0), max(b[1] - c[1], c[1] - b[3], 0))
                                                                          for c in D.SCREWS.values()) - D.SCREW_FREE / 2, 5.0)
            self.least(g, f"rule 14: {r} to the shell pads of J1 and to the keys", min(self.gap([b], shell), self.gap([b], keys)), 5.0)

    # ---- 3 antenna
    def check_antenna(self) -> None:
        g = "Antenna (rule 8)"
        turned = self.fps["U1"].GetOrientationDegrees()
        a = D.antenna(self.at("U1"))
        self.add(g, "antenna points to the top edge", f"{turned:g} degrees", "0 degrees", abs(turned) < 0.01)
        self.least(g, "antenna clear of the board under it", D.CUT_Y - a[3], 0.0)
        self.most(g, "antenna past the top edge of the board", -a[1], D.ANT_OVER_MAX)
        self.most(g, "board beside the module on the outer side", D.W - a[2], D.ANT_SIDE_MAX)
        self.least(g, "width of the cut-out beside the antenna", a[0] - D.CUT_X, D.ANT_FREE)
        s = D.display(self.at("J2"))
        others = {"cable plug in J1": D.plug(self.at("J1")), "J1": self.body("J1"), "J2": self.body("J2"), "display frame": s["panel"],
                  "display tail": s["wide"], "speaker frame": D.speaker(), "J3": self.body("J3")}
        for n, (x, y) in D.SCREWS.items():
            r = D.SCREW_FREE / 2
            others[f"screw {n}"] = (x - r, y - r, x + r, y + r)
        for n, b in others.items():
            if n.startswith("screw") and D.box_gap(a, b) > 40:
                continue
            self.least(g, f"antenna to {n}", D.box_gap(a, b), D.ANT_FREE)
        close = sorted(r for r in self.fps if not r.startswith("TP") and D.box_gap(a, self.body(r)) < D.ANT_FREE)
        self.add(g, "parts nearer than 15 mm: only the module and its own small parts", " ".join(close), " ".join(sorted(NEAR_ANTENNA)), set(close) <= NEAR_ANTENNA)
        zone = [z for z in self.fps["U1"].Zones() if z.GetIsRuleArea()]
        zb = boxes_of(zone[0]) if zone else (0, 0, 0, 0)
        cu = set(zone[0].GetLayerSet().CuStack()) if zone else set()
        self.add(g, "rule area of the module footprint", f"{zb[2] - zb[0]:.1f} x {zb[3] - zb[1]:.1f} on {len(cu)} layers", "48 x 21 on 4 layers",
                 abs(zb[2] - zb[0] - 48) < 0.1 and abs(zb[3] - zb[1] - 21) < 0.1 and len(cu) == 4)
        self.least(g, "rule area to the board under and beside it", min(D.CUT_Y - zb[3], zb[0] - D.CUT_X), 0.0)
        for net, lim in (("USB_DP", 14.0), ("USB_DN", 14.0), ("U0TXD", 4.0), ("U0RXD", 4.0)):
            for tp in self.with_net(net, "TP"):
                self.least(g, f"pad {net} to the antenna", D.box_gap(a, self.pads(tp)[0]), lim)

    # ---- 4 display
    def check_display(self) -> None:
        g = "Display"
        x, y = self.at("J2")
        s = D.display((x, y))
        end = s["tail"][1]
        wrong = []
        for pin in range(1, 41):
            # front view, tail up: the panel is turned by 180 degrees, pin 1 is at the right end of the tail
            px = s["tail"][2] - 0.5 - 0.5 * (pin - 1)
            over = [q.GetNumber() for q in self.fps["J2"].Pads() if q.GetNumber().isdigit() and abs(xy(q.GetPosition())[0] - px) <= 0.15]
            if over != [str(41 - pin)]:
                wrong.append(pin)
        up = [b for b in self.pads("J2", num="1")][0][3] < end
        self.add(g, "panel pin n over circuit 41 - n, solder tails away from the panel", f"wrong: {wrong}" if wrong else "40 of 40", "all", not wrong and up)
        p = s["panel"]
        self.least(g, "panel inside the board, smallest margin", min(p[0], D.W - p[2], D.H - p[3]), 2.5)
        slack = [D.TAIL_L + t - self.tail_path() for t in (-D.TAIL_TOL, D.TAIL_TOL)]
        self.add(g, "tail longer than its way to J2 (shortest and longest tail)", f"{slack[0]:.2f} to {slack[1]:.2f}", "at least 0", slack[0] >= 0)
        m = D.TAIL_X_TOL
        zones = [("display", p), ("tail", (s["tail"][0] - m, y + D.J2_REAR + D.J2_OPEN, s["tail"][2] + m, p[1])),
                 ("wide part of the tail", (s["wide"][0] - m, s["wide"][1] - 1, s["wide"][2] + m, s["wide"][3] + 1))]
        for n, z in zones:
            under = sorted(r for r, f in self.fps.items() if not f.IsFlipped() and D.box_gap(z, self.body(r)) <= 0)
            self.add(g, f"rule 12: parts and front pads under the {n}", " ".join(under) or "none", "none", not under)
            front = [t for t in self.board.GetTracks() if t.GetClass() == "PCB_VIA" and D.box_gap(z, boxes_of(t)) <= 0] if n != "display" else []
            self.add(g, f"rule 12: vias under the {n}", len(front), "0", not front)
        row = min(D.KEY_ROWS)
        self.least(g, "wall between the display and the first key row", row - D.KEY_CUT / 2 - p[3] - D.DISP_TOL, 2.0)

    def tail_path(self) -> float:
        """Way of the tail from the panel edge to its end in J2, with the drop as an S of two arcs."""
        drop = D.DISP_BACK + D.TAIL_EXIT - D.J2_SLOT
        run = D.TAIL_SPAN - D.J2_INSERT - 1.0
        r = (run * run + drop * drop) / (4 * drop)
        return D.TAIL_SPAN - run + 2 * r * 2 * math.atan2(drop, run)

    # ---- 5 heights
    def check_heights(self) -> None:
        g = "Heights"
        unknown = sorted({f.GetFPIDAsString().split(":")[1] for r, f in self.fps.items() if r in self.parts and not r.startswith("TP")} - set(D.HEIGHT))
        self.add(g, "height known for every footprint", " ".join(unknown) or "all", "all", not unknown)
        front = {r: D.HEIGHT.get(f.GetFPIDAsString().split(":")[1], 99.0) for r, f in self.fps.items() if r in self.parts and not r.startswith(("TP", "SW")) and not f.IsFlipped()}
        top = max(front, key=front.get)
        self.most(g, f"highest part on the front, {top}, under the case front at {D.FRONT_IN:g}", front[top], D.FRONT_IN - D.PART_GAP)
        self.least(g, "back of the panel with its pins over the board", D.DISP_BACK - D.DISP_PIN - D.DISP_TOL, 1.0)
        lo, hi = D.KEY_TOP - D.KEY_OUT[1], D.KEY_TOP - D.KEY_OUT[0]
        self.add(g, "outer face of the case front inside the range of the key maker", D.FRONT_OUT, f"{lo:g} to {hi:g}", lo <= D.FRONT_OUT <= hi)
        back = sorted(r for r, f in self.fps.items() if f.IsFlipped() and not r.startswith("TP"))
        self.add(g, "parts on the back", " ".join(back) or "none", "J3 only, soldered after the reflow", back == ["J3"])
        spk = D.speaker()
        self.least(g, "J3 with its plug to the speaker frame", D.box_gap(spk, self.body("J3")), 2.0)
        pins = [r for r in self.fps if r.startswith("SW") and D.box_gap(spk, self.body(r)) <= 0]
        self.add(g, "key pins over the speaker", " ".join(pins) or "none", "none", not pins)

    # ---- 6 rules of section 6
    def check_rules(self) -> None:
        P, gap, most, least = self.pads, self.gap, self.most, self.least
        sw = P("L1", "BUCK_SW") + P("U3", "BUCK_SW")
        g = "eFuse (rules 1, 2)"
        most(g, "C11 to pin IN of U2", gap(P("C11", "VBUS"), P("U2", "VBUS")), 1.0)
        most(g, "C11 ground to the ground pins of U2", gap(P("C11", "GND"), P("U2", "GND")), 2.5)
        most(g, "R3 to pin ILM", gap(P("R3", "EFUSE_ILM"), P("U2", "EFUSE_ILM")), 1.1)
        pad = P("R3", "EFUSE_ILM")[0]
        length = math.dist(((pad[0] + pad[2]) / 2, (pad[1] + pad[3]) / 2), xy([q for q in self.fps["U2"].Pads() if D.short(q.GetNetname()) == "EFUSE_ILM"][0].GetPosition()))
        most(g, "stray capacitance on ILM, pF, from the pad and a 0.2 mm track over 0.105 mm of prepreg",
             0.00885 * D.ER * ((pad[2] - pad[0]) * (pad[3] - pad[1]) + 0.6 * length) / 0.105, 5.0)
        for r, n in (("C12", "EFUSE_DVDT"), ("C14", "EFUSE_ITIMER"), ("C13", "EFUSE_OVLO"), ("C17", "EFUSE_EN")):
            most(g, f"{r} to its pin", gap(P(r, n), P("U2", n)), 2.5)
        for r, n in (("R11", "EFUSE_OVLO"), ("R12", "EFUSE_OVLO"), ("R4", "EFUSE_EN"), ("R5", "EFUSE_EN")):
            most(g, f"{r} to its pin", gap(P(r, n), P("U2", n)), 5.0)
        most(g, "C2 to pin OUT of U2", gap(P("C2", "5V0"), P("U2", "5V0")), 2.5)
        most(g, "U3 to pin OUT of U2", gap(P("U3", "5V0"), P("U2", "5V0")), 6.0)
        for r in ("R3", "C12", "C13", "C14", "C17", "R4", "R5", "R11", "R12"):
            least(g, f"{r} away from BUCK_SW", gap(P(r), sw), 5.0)
        g = "Input (rule 3)"
        for r in ("R101", "R102"):
            most(g, f"{r} to the VBUS pads of J1", gap(P(r, "VBUS"), P("J1", "VBUS")), 7.0)
            most(g, f"{r} to C1", gap(P(r, "VBUS_DAMP"), P("C1", "VBUS_DAMP")), 5.0)
        g = "Converter (rules 4 to 6)"
        most(g, "C2 to VIN of U3", gap(P("C2", "5V0"), P("U3", "5V0")), 1.5)
        most(g, "C2 ground to the ground pin of U3", gap(P("C2", "GND"), P("U3", "GND")), 2.5)
        most(g, "EN and MODE pins to C2", max(gap([b], P("C2", "5V0")) for b in P("U3", "5V0")), 2.0)
        most(g, "C3 ground to the ground of U3", gap(P("C3", "GND"), P("U3", "GND")), 4.0)
        most(g, "L1 to pin SW", gap(P("L1", "BUCK_SW"), P("U3", "BUCK_SW")), 1.5)
        most(g, "L1 to C3", gap(P("L1", "3V3"), P("C3", "3V3")), 2.5)
        most(g, "R13 to pin FB", gap(P("R13", "BUCK_FB"), P("U3", "BUCK_FB")), 2.5)
        most(g, "R14 to pin FB", gap(P("R14", "BUCK_FB"), P("U3", "BUCK_FB")), 1.5)
        most(g, "VOS pin to the pad of C3", gap(P("C3", "3V3"), P("U3", "3V3")), 7.0)
        least(g, "FB parts away from BUCK_SW and L1", gap(P("R13") + P("R14"), sw + [self.body("L1")]), 1.5)
        zones = [z for z in self.fps["L1"].Zones() if z.GetIsRuleArea() and z.GetDoNotAllowTracks() and z.GetDoNotAllowVias()]
        self.add(g, "rule area under L1 present", len(zones), "1", len(zones) == 1)
        g = "Module (rules 7, 9)"
        most(g, "C6 to module pin 2", gap(P("C6", "3V3"), P("U1", "3V3")), 2.0)
        most(g, "C4 to module pin 2", gap(P("C4", "3V3"), P("U1", "3V3")), 6.5)
        most(g, "R39 to the CHIP_PU pin", gap(P("R39", "CHIP_PU"), P("U1", "CHIP_PU")), 2.0)
        most(g, "R21 to the SCLK pin", gap(P("R21", "LCD_SCLK"), P("U1", "LCD_SCLK")), 3.0)
        for r, n in (("C15", "CC1_SENSE"), ("C16", "CC2_SENSE")):
            most(g, f"{r} to its module pin (no room beside the pin, see floorplan.md)", gap(P(r, n), P("U1", n)), 27.0)
            most(g, f"{r} beside its divider resistor", min(gap(P(r, n), P(q, n)) for q in self.with_net(n, "R")), 1.5)
        for r, n in (("R15", "CC1"), ("R16", "CC2")):
            most(g, f"{r} to J1", gap(P(r, n), P("J1", n)), 13.0)
        g = "USB and ESD (rules 10, 11)"
        most(g, "U6 to J1", gap(P("U6"), [b for b in P("J1") if b not in P("J1", num="SH")]), 2.5)
        for r, a, b in (("R19", "USB_DP_J1", "USB_DP"), ("R20", "USB_DN_J1", "USB_DN")):
            most(g, f"{r} to its module pin", gap(P(r, b), P("U1", b)), 3.0)
            least(g, f"U6 comes before {r}, seen from J1", gap(P(r, a), P("J1", a)) - gap(P("U6", a), P("J1", a)), 5.0)
        run = {}
        for n, num in (("USB_DP", "14"), ("USB_DN", "13")):
            r = {"USB_DP": "R19", "USB_DN": "R20"}[n]
            u6, r1, r2 = [xy(q.GetPosition()) for q in self.fps["U6"].Pads() if D.short(q.GetNetname()) == n + "_J1"][0], None, None
            for q in self.fps[r].Pads():
                if D.short(q.GetNetname()) == n:
                    r2 = xy(q.GetPosition())
                else:
                    r1 = xy(q.GetPosition())
            m = [xy(q.GetPosition()) for q in self.fps["U1"].Pads() if D.short(q.GetNetname()) == n][0]
            run[n] = sum(abs(a[0] - b[0]) + abs(a[1] - b[1]) for a, b in ((u6, r1), (r2, m)))
        most(g, "difference of the shortest D+ and D- ways", abs(run["USB_DP"] - run["USB_DN"]), 3.0)
        most(g, "longest shortest way, U6 to module", max(run.values()), 40.0)
        first = min(D.KEY_ROWS)
        for u, kind in (("U7", "ROW"), ("U8", "COL")):
            nets = sorted({D.short(n) for n in self.parts[u].pins.values()} - {"GND"})
            self.add(g, f"{u} carries the {kind.lower()} lines", " ".join(nets), "4 lines", len(nets) == 4 and all(kind in n for n in nets))
            most(g, f"{u} to the first key row", first - self.at(u)[1], 15.0)
            order = all(self.at(u)[1] > self.at(r)[1] for n in nets for r in self.with_net(n, "R"))
            self.add(g, f"{u} between the keys and the series resistors", "yes" if order else "no", "yes", order)
        areas = [z for z in self.board.Zones() if z.GetIsRuleArea() and "between pads 3 and 8" in z.GetZoneName()]
        self.add(g, "rule area between pads 3 and 8 of every array", len(areas), "3", len(areas) == 3)
        g = "Audio (rule 13)"
        most(g, "C9 to VDD of U5", gap(P("C9", "5V0"), P("U5", "5V0")), 1.5)
        most(g, "C5 to VDD of U5", gap(P("C5", "5V0"), P("U5", "5V0")), 4.0)
        most(g, "J3 to the outputs of U5", gap(P("J3"), P("U5", "SPK_P") + P("U5", "SPK_N")), 10.0)
        most(g, "R8 to pin SD_MODE", gap(P("R8", "AMP_SD_MODE"), P("U5", "AMP_SD_MODE")), 2.0)
        g = "Display parts"
        for r in self.with_net("3V3", "C"):
            if r in ("C7", "C8"):
                most(g, f"{r} to its J2 pads", gap(P(r, "3V3"), P("J2", "3V3")), 2.5)
        for i in range(1, 5):
            for r in self.with_net(f"LED_K{i}", "R"):
                most(g, f"{r} to its J2 pad", gap(P(r, f"LED_K{i}"), P("J2", f"LED_K{i}")), 13.0)
        g = "Keys (rule 15)"
        off, holes, solid = [], Counter(), []
        for i in range(16):
            r = f"SW{i + 1}"
            if math.dist(self.at(r), (D.KEY_COLS[i % 4], D.KEY_ROWS[i // 4])) > 0.001:
                off.append(r)
            if f"SW_ROW{i // 4}" not in {D.short(n) for n in self.parts[r].pins.values()} or f"SW_COL{i % 4}" not in {D.short(n) for n in self.parts[r].pins.values()}:
                off.append(r)
            for q in self.fps[r].Pads():
                holes[(round(q.GetDrillSize().x / 1e6, 3), q.GetAttribute() == pcbnew.PAD_ATTRIB_PTH)] += 1
                if q.GetLocalZoneConnection() == pcbnew.ZONE_CONNECTION_FULL:
                    solid.append(r)
        self.add(g, "keys on the 18 mm grid, rows and columns as in the netlist", " ".join(off) or "16 of 16", "all", not off)
        self.add(g, "holes: 5 plated 1.2 and 2 bare 1.8 per key", dict(holes), "80 and 32", holes == {(1.2, True): 80, (1.8, False): 32})
        self.add(g, "thermal relief on every key pad", " ".join(solid) or "yes", "yes", not solid)
        self.add(g, "board thickness against the 1.6 mm of the switch maker", D.THICKNESS, "1.6 ±10 %", abs(D.THICKNESS - 1.6) <= 0.16)
        clear = min(math.hypot(max(b[0] - c[0], c[0] - b[2], 0), max(b[1] - c[1], c[1] - b[3], 0)) for c in D.POSTS for r in self.fps if r.startswith("SW") for b in P(r))
        least(g, "case post to the nearest key pad", clear - D.POST_D / 2, 2.0)
        clear = min(math.hypot(max(b[0] - c[0], c[0] - b[2], 0), max(b[1] - c[1], c[1] - b[3], 0)) for c in D.SCREWS.values() for r in self.fps if r.startswith("SW") for b in P(r))
        least(g, "screw circle to the nearest key pad", clear - D.SCREW_FREE / 2, 1.0)
        g = "Assembly (rules 7, 16, 17)"
        smd_back = sorted(r for r, f in self.fps.items() if f.IsFlipped() and not r.startswith("TP") and any(q.GetAttribute() == pcbnew.PAD_ATTRIB_SMD for q in f.Pads()))
        self.add(g, "reflow parts on the back", " ".join(smd_back) or "none", "none", not smd_back)
        glob = [D.FIDUCIALS[r][:2] for r in D.FIDUCIALS if D.FIDUCIALS[r][2] == "global"]
        self.add(g, "global fiducials", len(glob), "3", len(glob) == 3)
        least(g, "global fiducials: area of their triangle, share of the board", abs((glob[1][0] - glob[0][0]) * (glob[2][1] - glob[0][1])
              - (glob[2][0] - glob[0][0]) * (glob[1][1] - glob[0][1])) / 2 / (D.W * D.H), 0.25)
        for part in ("J2", "U1", "U2", "U5"):
            near = [D.box_gap(self.body(part), self.body(r)) for r in D.FIDUCIALS if D.FIDUCIALS[r][2] == part]
            self.add(g, f"local fiducials at {part}, farthest", max(near) if near else 0.0, "2, at most 8", len(near) == 2 and max(near) <= 8.0)
        plane = [z for z in self.board.Zones() if not z.GetIsRuleArea() and z.GetLayer() == pcbnew.In1_Cu and z.GetNetname() == "GND"]
        edge = pcbnew.SHAPE_POLY_SET()
        self.board.GetBoardPolygonOutlines(edge, False)
        share = plane[0].GetFilledArea() / edge.Area() if plane else 0.0
        least(g, "ground plane on layer 2, share of the board area", float(share), 0.90)
        self.add(g, "plane in one piece", plane[0].GetFilledPolysList(pcbnew.In1_Cu).OutlineCount() if plane else 0, "1",
                 bool(plane) and plane[0].GetFilledPolysList(pcbnew.In1_Cu).OutlineCount() == 1)

    # ---- 7 test pads
    def check_pads(self) -> None:
        g = "Test pads (section 5)"
        tps = {r: f for r, f in self.fps.items() if r.startswith("TP")}
        self.add(g, "pads", len(tps), "40", len(tps) == 40)
        front = sorted(r for r, f in tps.items() if not f.IsFlipped())
        self.add(g, "all on the back", " ".join(front) or "yes", "yes", not front)
        row = {}
        for r in tps:
            if self.places[r].block == "fixture":
                row[D.short(next(iter(self.parts[r].pins.values())))] = r
        order = sorted(row, key=lambda n: self.at(row[n]))
        self.add(g, "programming row: nets from the left, seen from the front", " ".join(order), " ".join(D.FIXTURE_NETS), order == D.FIXTURE_NETS)
        pts = [self.at(row[n]) for n in order]
        grid = all(abs(b[0] - a[0] - 2.54) < 0.001 and abs(b[1] - a[1]) < 0.001 for a, b in zip(pts, pts[1:]))
        self.add(g, "programming row on a 2.54 mm grid", "yes" if grid else "no", "yes", grid)
        small = min(min(b[2] - b[0], b[3] - b[1]) for r in row.values() for b in self.pads(r)) if row else 0.0
        self.least(g, "programming row: pad size", small, 1.5)
        for net, lim in (("U0TXD", 3.0), ("U0RXD", 5.0), ("CHIP_PU", 4.0)):
            if net in row:
                self.most(g, f"pad {net} to its module pin", self.gap(self.pads(row[net]), self.pads("U1", net)), lim)
        silk = Counter(i.GetText() for i in self.board.GetDrawings() if i.GetClass() == "PCB_TEXT" and i.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS))
        want = Counter(r if not r.startswith("TP") else D.PAD_TEXT.get(D.short(next(iter(p.pins.values()))), D.short(next(iter(p.pins.values())))) for r, p in self.parts.items())
        lost = sorted((want - silk).elements())
        self.add(g, "name of every part and pad printed", " ".join(lost) or f"{sum(want.values())} names", "all", not lost)
        near = min((math.dist(self.at(a), self.at(b)), a, b) for a in tps for b in tps if a < b)
        self.least(g, f"centre to centre, closest {near[1]} and {near[2]}", near[0], 2.4)
        others = {r: self.pads(r) for r in self.fps if any(q.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and q.GetDrillSize().x > 5e5 for q in self.fps[r].Pads())}
        d, a, b = min((self.gap(self.pads(t), o), t, r) for t in tps for r, o in others.items())
        self.least(g, f"probe to the next soldered pin, closest {a} and {b}", d, 1.5)
        d = min(math.dist(self.at(t), c) - D.SCREW_FREE / 2 - 0.75 for t in tps for c in D.SCREWS.values())
        self.least(g, "probe to a screw circle", d, 0.5)
        d = min(math.dist(self.at(t), c) - D.POST_D / 2 - 0.75 for t in tps for c in D.POSTS)
        self.least(g, "probe to a case post", d, 0.5)
        self.least(g, "probe to J3", min(D.box_gap(self.body("J3"), self.pads(t)[0]) for t in tps), 2.0)

    # ---- 8 unconnected length
    LIMITS = {"VBUS": 45, "VBUS_DAMP": 9, "5V0": 95, "BUCK_SW": 3, "BUCK_FB": 6, "EFUSE_ILM": 3, "EFUSE_ITIMER": 4, "EFUSE_DVDT": 4, "EFUSE_OVLO": 12,
              "EFUSE_EN": 11, "CHIP_PU": 9, "SUPERVISOR_RESET": 14, "USB_DP_J1": 34, "USB_DN_J1": 34, "USB_DP": 7, "USB_DN": 7, "SPK_P": 11, "SPK_N": 11,
              "AMP_SD_MODE": 4, "I2S_BCLK": 50, "I2S_LRCLK": 50, "I2S_DOUT": 50, "LCD_SCLK": 5, "LCD_SCLK_J2": 65, "LCD_MOSI": 65, "LCD_CS": 65,
              "LCD_DC": 70, "LCD_RES": 75, "CC1": 17, "CC2": 14, "U0TXD": 4, "U0RXD": 6, "3V3": 230}

    def check_lengths(self) -> None:
        by_net = defaultdict(list)
        for f in self.board.GetFootprints():
            for q in f.Pads():
                if q.GetNetname():
                    by_net[D.short(q.GetNetname())].append(xy(q.GetPosition()))
        for net, lim in self.LIMITS.items():
            pts = by_net.get(net, [])
            total, left = 0.0, list(range(1, len(pts)))
            best = {i: math.dist(pts[0], pts[i]) for i in left}
            while left:
                i = min(left, key=best.get)
                total += best[i]
                left.remove(i)
                for j in left:
                    best[j] = min(best[j], math.dist(pts[i], pts[j]))
            self.lengths.append((net, len(pts), total, lim))
            self.most("Shortest tree of the net", f"{net}, {len(pts)} pads", total, float(lim)) if pts else self.add("Shortest tree of the net", net, "no pads", "pads", False)

    # ---- 9 KiCad
    def check_kicad(self) -> None:
        g = "KiCad"
        size = (D.W, D.H + max(0.0, -D.antenna(self.at("U1"))[1]))
        self.add(g, "board size inside the assembly limit for 0.5 mm pitch", f"{size[0]:g} x {size[1]:g}", "250 x 250", max(size) <= 250)
        if not self.drc:
            return
        with tempfile.TemporaryDirectory() as tmp:
            # one folder with schematic and board under the same name, as KiCad wants it
            t = Path(tmp) / "a" / "b" / "kicad"
            t.mkdir(parents=True)
            for f in D.SCH_KICAD.iterdir():
                if f.suffix in (".kicad_sch", ".kicad_sym") or f.name == "sym-lib-table":
                    shutil.copyfile(f, t / f.name)
            shutil.copytree(D.SCH_PRETTY, t / "soundbox.pretty")
            shutil.copytree(self.folder / "soundbox-layout.pretty", t / "soundbox-layout.pretty")
            for s in ("kicad_pcb", "kicad_pro", "kicad_dru"):
                shutil.copyfile(self.folder / f"{D.NAME}.{s}", t / f"{D.NAME}.{s}")
            (t / "fp-lib-table").write_text((self.folder / "fp-lib-table").read_text(encoding="utf-8").replace("${KIPRJMOD}/../../schematic/kicad/", "${KIPRJMOD}/"),
                                            encoding="utf-8")
            out = Path(tmp) / "drc.json"
            run = subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "--severity-all", "--schematic-parity", "--units", "mm", "-o", str(out),
                                  str(t / f"{D.NAME}.kicad_pcb")], capture_output=True, text=True)
            if not out.exists():
                self.add(g, "design rule check ran", (run.stderr or run.stdout).strip()[-200:], "a report", False)
                return
            r = json.loads(out.read_text(encoding="utf-8"))
        self.drc_counts = Counter(v["type"] for v in r["violations"]) + Counter(v["type"] for v in r["unconnected_items"])
        parity = Counter(v["type"] for v in r["schematic_parity"])
        bad = {k: n for k, n in self.drc_counts.items() if k not in ALLOWED_DRC}
        detail = "; ".join(f"{v['type']}: " + " / ".join(i["description"] for i in v["items"]) for v in r["violations"] if v["type"] not in ALLOWED_DRC)
        self.add(g, "design rule check with all rules of the .kicad_dru file, missing tracks included", (f"{bad} {detail}"[:400]) if bad else "no finding", "no finding", not bad)
        pd = "; ".join(v["description"] + " " + " / ".join(i["description"] for i in v["items"]) for v in r["schematic_parity"])
        self.add(g, "board against the schematic files", f"{dict(parity)} {pd}"[:400] if parity else "no difference", "no difference", not parity)

    def run(self) -> int:
        self.check_netlist()
        if any(not r[4] for r in self.rows[:4]):
            return self.failed()                       # a wrong part list makes the rest meaningless
        for f in (self.check_room, self.check_antenna, self.check_display, self.check_heights, self.check_rules, self.check_pads, self.check_lengths, self.check_kicad):
            f()
        if self.with_copper:
            check_copper(self)
        return self.failed()

    def failed(self) -> int:
        return sum(1 for r in self.rows if not r[4])

    def report(self) -> str:
        n = self.failed()
        out = ["# Board check", "", "Written by `tools/lay_check.py`. Lengths in mm.", "",
               f"**{len(self.rows)} checks, {n} failed.** Board {D.W:g} x {D.H:g} mm.", ""]
        unused = sorted(set(self.places) - set(self.parts))
        if unused:
            out += [f"In `placement.csv` but no longer in the netlist: {' '.join(unused)}.", ""]
        last = None
        for g, what, m, lim, ok in self.rows:
            if g != last:
                out += ["", f"## {g}", "", "| Check | Measured | Limit | |", "| --- | --- | --- | --- |"]
                last = g
            out.append(f"| {what} | {m} | {lim} | {'ok' if ok else '**FAILED**'} |".replace("\n", " "))
        return re.sub(r"\n{3,}", "\n\n", "\n".join(out)) + "\n"


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    c = Checker(Path(args[0]).resolve() if args else D.KICAD)
    bad = c.run()
    if "--no-report" not in sys.argv:
        D.OUTPUT.mkdir(exist_ok=True)
        (D.OUTPUT / "check-results.md").write_text(c.report(), encoding="utf-8")
    for group, what, m, lim, ok in c.rows:
        if not ok:
            print(f"FAILED  {group}: {what}: {m} (limit: {lim})")
    print(f"{len(c.rows)} checks, {bad} failed")
    sys.exit(1 if bad else 0)
