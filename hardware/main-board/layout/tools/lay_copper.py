#!/usr/bin/env python3
"""Reads the copper files in ../copper/ and lays their tracks, vias and copper areas on the board.

Format, one item per line; '#' starts a comment:

    net 5V0                                   the following lines belong to this net (short name)
    F 0.5 : U2.6 | 60.25,33.0 | C2.1          track on a layer (F, L2, L3, B), width in mm, points separated by '|'
    via 61.6,33.2 | 61.6,34.1                 vias, 0.70 mm with a 0.30 mm hole
    area F 2 solid : 58.5,32.5 | 62,32.5 ...  copper area: layer, priority, solid or thermal pads, corner points;
                                              a further number is its gap to other nets, else RULE["area_gap"]
    apart J2.10 | J2.12                       these pads get no copper area, only their own track (pins at 0.5 mm pitch)

A point is  x,y  in mm, or  REF.PAD  (centre of the pad), or  REF.PAD+dx,dy  or  REF.PAD-dx,dy.
Each half of  x,y  may also be  REF.PADx  or  REF.PADy, for example  U1.20x,26.5 .
"""

from __future__ import annotations

import hashlib
import re
import sys
from dataclasses import dataclass
from pathlib import Path

import pcbnew

import lay_data as D

COPPER = D.LAYOUT / "copper"
LAYERS = {"F": pcbnew.F_Cu, "L2": pcbnew.In1_Cu, "L3": pcbnew.In2_Cu, "B": pcbnew.B_Cu}
MM = pcbnew.FromMM


@dataclass
class Item:
    kind: str                 # track, via, area, apart (net holds REF.PAD)
    net: str
    layer: str
    width: float
    points: list[tuple[float, float]]
    where: str                # file:line, for messages
    priority: int = 0
    solid: bool = False
    gap: float = 0.0


def pad_table(board) -> dict[str, tuple[float, float]]:
    out: dict[str, tuple[float, float]] = {}
    for f in board.GetFootprints():
        for p in f.Pads():
            c = p.GetPosition()
            out.setdefault(f"{f.GetReference()}.{p.GetNumber()}", (c.x / 1e6 - D.PAGE[0], c.y / 1e6 - D.PAGE[1]))
    return out


def point(s: str, pads: dict[str, tuple[float, float]]) -> tuple[float, float]:
    s = s.strip()
    m = re.fullmatch(r"([A-Z]+\d+\.\w+?)([+-])(-?[\d.]+),(-?[\d.]+)", s)
    if m:
        x, y = pads[m[1]]
        k = 1 if m[2] == "+" else -1
        return x + k * float(m[3]), y + float(m[4])
    if "," not in s:
        return pads[s]
    out = []
    for part in s.split(","):
        part = part.strip()
        m = re.fullmatch(r"([A-Z]+\d+\.\w+?)([xy])", part)
        out.append(pads[m[1]]["xy".index(m[2])] if m else float(part))
    if len(out) != 2:
        raise ValueError(s)
    return out[0], out[1]


def read(path: Path, pads: dict[str, tuple[float, float]]) -> list[Item]:
    items: list[Item] = []
    net = ""
    for no, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        s = raw.split("#", 1)[0].strip()
        if not s:
            continue
        where = f"{path.name}:{no}"
        try:
            if s.startswith("net "):
                net = s[4:].strip()
            elif s.startswith("apart "):
                items += [Item("apart", p.strip(), "", 0.0, [], where) for p in s[6:].split("|")]
            elif s.startswith("via "):
                items += [Item("via", net, "", D.RULE["via"], [point(p, pads)], where) for p in s[4:].split("|")]
            else:
                head, pts = s.split(":", 1)
                points = [point(p, pads) for p in pts.split("|")]
                h = head.split()
                if h[0] == "area":
                    items.append(Item("area", net, h[1], 0.0, points, where, int(h[2]), h[3] == "solid", float(h[4]) if len(h) > 4 else D.RULE["area_gap"]))
                else:
                    items.append(Item("track", net, h[0], float(h[1]), points, where))
        except (KeyError, ValueError, IndexError) as e:
            raise SystemExit(f"{where}: cannot read '{s}' ({e!r})") from e
    return items


def files() -> list[Path]:
    return sorted(COPPER.glob("*.txt"))


def lay(board, nets: dict[str, "pcbnew.NETINFO_ITEM"], paths: list[Path], at) -> dict[str, int]:
    """Puts every item of the files on the board. nets: short name -> net."""
    pads = pad_table(board)
    count = {"track": 0, "via": 0, "area": 0}
    solid: list[tuple] = []
    for path in paths:
        for it in read(path, pads):
            if it.kind == "apart":
                ref, num = it.net.split(".")
                for p in board.FindFootprintByReference(ref).Pads():
                    if p.GetNumber() == num:
                        p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_NONE)
                continue
            if it.net not in nets:
                raise SystemExit(f"{it.where}: no net {it.net}")
            net = nets[it.net]
            count[it.kind] += 1
            if it.kind == "track":
                for a, b in zip(it.points, it.points[1:]):
                    if abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6:
                        continue
                    t = pcbnew.PCB_TRACK(board)
                    t.SetStart(at(*a))
                    t.SetEnd(at(*b))
                    t.SetWidth(MM(it.width))
                    t.SetLayer(LAYERS[it.layer])
                    t.SetNet(net)
                    board.Add(t)
            elif it.kind == "via":
                v = pcbnew.PCB_VIA(board)
                v.SetPosition(at(*it.points[0]))
                v.SetWidth(MM(D.RULE["via"]))
                v.SetDrill(MM(D.RULE["drill"]))
                v.SetNet(net)
                board.Add(v)
            else:
                z = pcbnew.ZONE(board)
                z.SetZoneName(f"{it.net} {it.layer} {it.where}")
                z.SetLayer(LAYERS[it.layer])
                z.SetNet(net)
                z.SetAssignedPriority(it.priority)
                o = z.Outline()
                o.NewOutline()
                for p in it.points:
                    o.Append(at(*p))
                z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL if it.solid else pcbnew.ZONE_CONNECTION_THERMAL)
                z.SetThermalReliefGap(MM(0.25))
                z.SetThermalReliefSpokeWidth(MM(0.40))
                z.SetMinThickness(MM(0.20))
                z.SetLocalClearance(MM(it.gap))
                z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
                board.Add(z)
                if it.solid:
                    solid.append((net.GetNetCode(), LAYERS[it.layer], z.Outline()))
    # a pad inside a solid area is solid for every area of its net, or the ground area around it would count its spokes
    for f in board.GetFootprints():
        for p in f.Pads():
            if any(p.GetNetCode() == n and p.IsOnLayer(la) and o.Contains(p.GetPosition()) for n, la, o in solid):
                p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    return count


REVIEWED = COPPER / "reviewed.csv"


def reviewed() -> dict[str, str]:
    """Fingerprints of the placement that the copper was last looked at with."""
    if not REVIEWED.exists():
        return {}
    return dict(line.split(",") for line in REVIEWED.read_text(encoding="utf-8").split()[1:])


def fingerprint(board) -> dict[str, str]:
    """Net -> short hash of its pad positions. A changed hash means: this net's copper was drawn for another placement."""
    by: dict[str, list[str]] = {}
    for f in board.GetFootprints():
        for p in f.Pads():
            if p.GetNetname():
                c = p.GetPosition()
                by.setdefault(D.short(p.GetNetname()), []).append(f"{f.GetReference()}.{p.GetNumber()} {c.x} {c.y}")
    return {n: hashlib.sha256("\n".join(sorted(v)).encode()).hexdigest()[:10] for n, v in by.items()}


if __name__ == "__main__":
    # python3 tools/lay_copper.py accept      after looking at the copper: remember the placement it belongs to
    if sys.argv[1:] != ["accept"]:
        raise SystemExit(__doc__)
    now = fingerprint(pcbnew.LoadBoard(str(D.KICAD / f"{D.NAME}.kicad_pcb")))
    REVIEWED.write_text("net,pads\n" + "".join(f"{n},{h}\n" for n, h in sorted(now.items())), encoding="utf-8")
    print(f"{len(now)} nets accepted")
