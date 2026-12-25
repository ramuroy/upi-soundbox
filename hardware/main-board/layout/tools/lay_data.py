#!/usr/bin/env python3
"""Numbers of the main board layout, each with its source, and the readers for the netlist and the placement table.

All lengths in mm. Origin: upper left corner of the board, x to the right, y down, seen from the front.
PDF names are files in hardware/main-board/datasheets/.
"""

from __future__ import annotations

import csv
import re
from dataclasses import dataclass, field
from pathlib import Path

LAYOUT = Path(__file__).resolve().parent.parent
BOARD_DIR = LAYOUT.parent
SCHEMATIC = BOARD_DIR / "schematic"
NETLIST = SCHEMATIC / "output" / "soundbox-main.net"
SCH_KICAD = SCHEMATIC / "kicad"
SCH_PRETTY = SCH_KICAD / "soundbox.pretty"
KICAD = LAYOUT / "kicad"
OUTPUT = LAYOUT / "output"
TABLE = LAYOUT / "placement.csv"
NAME = "soundbox-main"

# ---------------------------------------------------------------- board
W, H = 90.0, 178.0
CUT_X, CUT_Y = 55.0, 6.0          # cut-out for the antenna: everything right of CUT_X and above CUT_Y is not board
CORNER, CUT_R = 2.0, 1.0          # outer corner radius; inner radius of the cut-out (milled)
OUTLINE = [(0, 0), (CUT_X, 0), (CUT_X, CUT_Y), (W, CUT_Y), (W, H), (0, H)]
PAGE = (60.0, 45.0)               # where the board corner lies on the KiCad page

# ---------------------------------------------------------------- module: espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf p.42
MODULE_W, MODULE_L, MODULE_T, ANT_L = 18.0, 25.5, 3.25, 6.0          # 3.1 +0.15
ANT_FREE = 15.0                   # hardware design guidelines p.33 and p.34: 15 mm in every direction, 15 mm of board cut away
ANT_SIDE_MAX = 2.0                # guidelines p.34: at most 2 mm of board beside the module on the outer side
ANT_OVER_MAX = 1.0                # guidelines p.34: antenna at most 1 mm out of the board outline

# ---------------------------------------------------------------- display: newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf p.4
DISP_W, DISP_L, DISP_T, DISP_TOL = 50.0, 69.2, 2.39, 0.20
DISP_PIN = 1.20                   # four locating pins on the back, 1.00 ±0.20
ACTIVE = (3.40, 57.60, 3.05)      # side border, length, border at the end away from the tail
TAIL_L, TAIL_TOL, TAIL_W, TAIL_X, TAIL_X_TOL = 30.0, 0.50, 20.5, 14.75, 0.50
WIDE_W, WIDE_FROM, WIDE_TO = 39.0, 4.85, 14.85                       # wide part of the tail, measured from the panel edge
TAIL_PARTS = 1.50                 # parts on the wide part, from the contact side, maximum
TAIL_EXIT = 1.48                  # contact side of the tail over the back of the panel, measured in the side view of p.4

# ---------------------------------------------------------------- J2: molex-54132-4062-SD-54132-064-revG.pdf p.1, p.2
J2_REAR = -1.35                   # rear edge of the housing in the footprint
J2_DEPTH, J2_INSERT, J2_OPEN, J2_T = 3.95, 3.60, 6.55, 2.20          # height 2.0 +0.2
J2_SLOT = 0.85                    # contact side of the tail over the board, measured in section J-J
TAIL_SPAN = 28.6                  # panel edge to the end of the tail in J2, along the board. Shorter than the tail: see floorplan.md

# ---------------------------------------------------------------- J1: gct-USB4105-drawing-revB4.pdf p.1
J1_EDGE = 3.67                    # origin of the footprint to the board edge line
PLUG_W, PLUG_T, PLUG_GAP = 12.35, 6.5, 1.85   # plug body: height and gap from the drawing, 12.35 from the USB Type-C specification
J1_AXIS = 1.73                    # centre of the socket over the board

# ---------------------------------------------------------------- keypad: aratas-omron-B3W-A075-E1-08.pdf p.5, aratas-omron-B32-A077-E1-08.pdf p.3
PITCH = 18.0
KEY_COLS, KEY_ROWS = (18.0, 36.0, 54.0, 72.0), (114.0, 132.0, 150.0, 168.0)
KEY_TOP, KEY_TOP_TOL, KEY_CAP, KEY_CUT = 10.0, 0.40, 12.15, 12.2     # face of the key top over the board; cap 12 ±0.15; case cut-out
KEY_OUT = (1.0, 2.0)              # the face of the key top stands this far out of the case front
SW_PINS = 3.5                     # terminals below the board surface

# ---------------------------------------------------------------- case, as this floor plan assumes it
FRONT_OUT = KEY_TOP - 1.5         # outer face of the case front over the board
FRONT_WALL = 2.0
FRONT_IN = FRONT_OUT - FRONT_WALL
GASKET = 0.5                      # soft frame between the panel and the case front
DISP_BACK = FRONT_IN - GASKET - DISP_T
PART_GAP = 1.0                    # at least this much air between a part and the case front

# ---------------------------------------------------------------- speaker: visaton-FRS-7-2011-2012.pdf p.1
SPK_FRAME, SPK_DEPTH, SPK_BASKET, SPK_CUT, SPK_HOLES = 66.5, 32.0, 62.0, 61.0, 75.5
SPK_AT = (45.0, 70.5)             # behind the display
SPK_GAP = 5.0                     # magnet to the back of the board

# ---------------------------------------------------------------- J3: jst-XH-catalog-eXH-2025-07.pdf p.2
J3_MATED = 9.8

# ---------------------------------------------------------------- holes, supports, fiducials
SCREW_D, SCREW_FREE = 3.2, 7.0    # M3; free circle for head, washer and post
SCREWS = {"H1": (5.0, 5.0), "H2": (85.0, 42.0), "H3": (5.0, 109.5), "H4": (85.0, 109.5), "H5": (5.0, 173.0), "H6": (85.0, 173.0)}
POST_D, POST_FREE = 6.0, 7.0      # plastic posts of the case back, on the solder mask, against the key force
POSTS = [(x, y) for y in (123.0, 141.0, 159.0) for x in (27.0, 45.0, 63.0)]
FIDUCIALS = {"FID1": (4.5, 30.0, "global"), "FID2": (5.0, 163.0, "global"), "FID3": (85.0, 163.0, "global"),
             "FID4": (10.6, 4.6, "J2"), "FID5": (41.5, 15.6, "J2"), "FID6": (62.0, 9.6, "U1"), "FID7": (71.0, 30.5, "U1"),
             "FID8": (54.9, 37.6, "U2"), "FID9": (66.8, 28.0, "U2"), "FID10": (71.0, 52.6, "U5"), "FID11": (80.4, 52.6, "U5")}

# ---------------------------------------------------------------- PCB Power, read on 2026-12-25; see fabrication.md for the pages
FAB = {"track": 0.09, "space": 0.09, "track_in": 0.125, "space_in": 0.125, "edge_out": 0.20, "edge_in": 0.25, "ring_out": 0.10,
       "ring_in": 0.125, "drill_copper": 0.20, "drill_drill": 0.15, "mask_web": 0.08, "text": 1.0, "text_line": 0.10, "part_edge": 3.0,
       "hole_tol": 0.10, "legend_copper": 0.20, "assembly_fine": (250.0, 250.0), "assembly_fine_other_page": (150.0, 150.0)}
# rules used on this board
RULE = {"clearance": 0.20, "track": 0.20, "pair_track": 0.16, "pair_gap": 0.20, "area_gap": 0.20, "via": 0.70, "drill": 0.30, "edge": 0.50, "hole_copper": 0.30,
        "hole_hole": 0.30, "ring": 0.15, "text": 1.0, "text_line": 0.15, "mask_web": 0.08}
STACK = [("F.Cu", "copper", 0.035), ("dielectric 1", "prepreg", 0.105), ("In1.Cu", "copper", 0.035), ("dielectric 2", "core", 1.20),
         ("In2.Cu", "copper", 0.035), ("dielectric 3", "prepreg", 0.105), ("B.Cu", "copper", 0.035)]
THICKNESS = sum(s[2] for s in STACK)
ER = 4.3

# net classes: name -> (track, clearance, via, drill, nets)
CLASSES = {
    "power": (1.00, 0.20, 0.70, 0.30, ["VBUS", "VBUS_DAMP", "5V0"]),
    "supply": (0.50, 0.20, 0.70, 0.30, ["3V3", "BUCK_SW", "GND"]),
    "speaker": (0.80, 0.20, 0.70, 0.30, ["SPK_P", "SPK_N"]),
    "backlight": (0.30, 0.20, 0.70, 0.30, ["BL_DRAIN", "LED_K1", "LED_K2", "LED_K3", "LED_K4"]),
    "usb": (0.16, 0.20, 0.70, 0.30, ["USB_DP", "USB_DN", "USB_DP_J1", "USB_DN_J1"]),
}

# ---------------------------------------------------------------- copper: what lay_route_check.py asks for
# thickness taken as left at worst after making the board: 33 µm outside, 25 µm inside, 20 µm in the holes, from 35 µm nominal
# (own assumption after the usual IPC class 2 figures; the board maker publishes none). rho at 60 °C in ohm mm
COPPER = {"outer": 0.033, "inner": 0.025, "via": 0.020, "rho": 1.72e-5 * (1 + 0.00393 * 40)}
TEMP_RISE = 10.0                  # K, at the full current for ever
VIA_AMPS = 0.70                   # one 0.30 mm hole: 0.0188 mm² of copper, IPC-2221B inner curve, 10 K
PEAK_AMPS = 1.3                   # highest peak on 5V0, amplifier at full volume from 4.5 V (design/budget)
EFUSE_OHM = 0.0183 * 1.25         # TPS25974, IN to OUT: 18.3 mOhm at most at 25 °C (ti-TPS2597-SLVSGG5D.pdf p.7), +25 % when hot is an estimate
LIMIT_AMPS = 1.98                 # largest current limit of the eFuse with its resistor (design/owner-decisions.md)
VBUS_AREA = 230.0                 # mm² at most, layer 1 and 3 together: copper before the eFuse sees all that the charger can give
# text, net, layer, from, to, current. An end is (part, pads) or a box (x0, y0, x1, y1) around a group of vias
POWER_PATHS = [
    ("J1 right contacts to their vias", "VBUS", "F", ("J1", {"A4", "B9"}), (50.0, 8.6, 50.8, 13.6), LIMIT_AMPS / 2),
    ("J1 left contacts to their vias", "VBUS", "F", ("J1", {"A9", "B4"}), (45.5, 8.4, 46.3, 10.0), LIMIT_AMPS / 2),
    ("J1 to U2", "VBUS", "L3", (50.0, 8.6, 50.8, 13.6), (59.0, 25.6, 61.4, 27.7), LIMIT_AMPS),
    ("J1 left contacts to the rest", "VBUS", "L3", (45.5, 8.4, 46.3, 10.0), (50.0, 8.6, 50.8, 13.6), LIMIT_AMPS / 2),
    ("vias to the upper end of pin IN", "VBUS", "F", (59.0, 25.6, 61.4, 27.7), ("U2", {"5"}), LIMIT_AMPS / 2),
    ("vias to the lower end of pin IN", "VBUS", "F", (58.0, 32.6, 59.6, 33.3), ("U2", {"5"}), LIMIT_AMPS / 2),
    ("upper to lower vias of pin IN", "VBUS", "L3", (59.0, 25.6, 61.4, 27.7), (58.0, 32.6, 59.6, 33.3), LIMIT_AMPS / 2),
    ("upper end of pin OUT to its vias", "5V0", "F", ("U2", {"6"}), (60.5, 28.1, 62.0, 29.6), LIMIT_AMPS / 2),
    ("lower end of pin OUT to C2 and the vias", "5V0", "F", ("U2", {"6"}), (61.4, 33.0, 62.0, 35.4), LIMIT_AMPS / 2),
    ("C2 to the converter", "5V0", "F", ("C2", {"1"}), ("U3", {"8"}), 0.5),
    ("U2 to the amplifier", "5V0", "L3", (61.4, 33.0, 62.0, 35.4), (76.4, 57.8, 80.6, 59.8), PEAK_AMPS),
    ("vias to pin VDD of U5", "5V0", "F", (76.4, 57.8, 77.4, 59.8), ("U5", {"7", "8"}), PEAK_AMPS),
    ("U2 to the backlight", "5V0", "L3", (58.4, 33.9, 59.3, 36.5), (19.3, 7.5, 20.2, 8.5), 0.124),
    ("U3 to L1", "BUCK_SW", "F", ("U3", {"4"}), ("L1", {"1"}), 0.7),
    ("L1 to C3", "3V3", "F", ("L1", {"2"}), ("C3", {"1"}), 0.5),
    ("C3 to the vias", "3V3", "F", ("C3", {"1"}), (68.0, 40.0, 69.9, 42.9), 0.5),
    ("converter to the module", "3V3", "L3", (68.0, 40.0, 69.9, 42.9), (63.4, 7.6, 65.3, 10.4), 0.5),
    ("vias to module pin 2", "3V3", "F", (63.4, 7.6, 65.3, 10.4), ("U1", {"2"}), 0.5),
]
POWER_VIAS = [
    ("J1 right contacts", "VBUS", (50.0, 8.6, 50.8, 13.6), LIMIT_AMPS), ("J1 left contacts", "VBUS", (45.5, 8.4, 46.3, 10.0), LIMIT_AMPS / 2),
    ("pin IN of U2, both ends", "VBUS", (57.9, 25.6, 61.4, 33.4), LIMIT_AMPS), ("pin OUT of U2 and C2", "5V0", (58.4, 28.0, 62.1, 36.5), LIMIT_AMPS),
    ("amplifier", "5V0", (76.4, 57.8, 80.6, 59.8), PEAK_AMPS), ("converter output", "3V3", (68.0, 40.0, 69.9, 42.9), 1.0),
    ("module", "3V3", (63.4, 7.6, 65.3, 10.4), 0.5),
]
WIDE_TRACKS = [("SPK_P", "U5", 0.8, 3.0), ("SPK_N", "U5", 0.8, 3.0)]       # net, part, width, how far from the part it may be thinner
HEAT_VIAS = [("pin IN of U2", "VBUS", (57.9, 25.6, 61.4, 33.4), 6), ("pin OUT of U2", "5V0", (58.4, 28.0, 62.1, 36.5), 6),
             ("ground of U3 and C2", "GND", (60.4, 33.9, 65.2, 40.0), 6), ("ground of U5", "GND", (69.8, 53.0, 77.4, 60.9), 6)]
PLANE_HOLE = 3.0                  # longest hole in the plane that is not a part's own hole
PAD_GAP = 0.17                    # PCB Power, assembly page: pads at least this far apart without a solder dam
# vias that need no return via beside them: two DC voltage dividers with 0.1 µF, and D+/D-, whose vias lead to a test pad only
NO_RETURN = {"CC1_SENSE", "CC2_SENSE", "USB_DP", "USB_DN"}
RETURN_VIA = 3.0                  # signal via to the next ground via
STITCH = 6.0                      # ground copper to the next ground via: a tenth of the wavelength at 2.45 GHz in the board (59 mm)
TAIL_FREE = [(16.75, 13.45, 39.25, 35.6), (7.5, 19.75, 48.5, 31.75)]              # no vias here (rule 12), so no stitching either

# largest height of each part over the board, by footprint. Source in the comment
HEIGHT = {
    "ESP32-S3-WROOM-1": 3.25,                              # module datasheet p.42
    "Molex_54132-4062_1x40_P0.5mm_BottomContact": 2.20,    # drawing p.1
    "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal": 3.46,     # drawing p.1: 3.31 ±0.15
    "Omron_B3W-4150_12x12mm": KEY_TOP + KEY_TOP_TOL,       # key top, goes through the case front
    "C_Murata_GCJ_1210": 2.85, "C_Murata_GCJ_1206": 1.90, "C_Murata_GCJ_0603": 0.90,       # Murata data sheets p.1, T
    "R_0603_1608Metric": 0.55, "R_1206_3216Metric": 0.70,  # KOA data sheets, size tables
    "L_Murata_DFE252012F_2.5x2.0mm": 1.20, "LED_Kingbright_APT1608_0603": 0.85,
    "TI_RPW0010A_VQFN-HR-10_2x2mm": 1.00, "TI_DRL0008A_SOT-5X3-8": 0.60, "TI_DBZ0003A_SOT-23-3": 1.12,
    "ADI_T1633+4_TQFN-16_3x3mm_EP1.23mm": 0.80, "TI_DQA0010A_USON-10_1x2.5mm": 0.55, "AOS_SOT23_PO-00001": 1.25,
    "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical": J3_MATED,
}

# text printed beside a test pad, when it is not the net name itself
PAD_TEXT = {"U0TXD": "TXD", "U0RXD": "RXD", "USB_DP": "D+", "USB_DN": "D-", "EFUSE_EN": "EN", "EFUSE_OVLO": "OVLO", "3V3": "3V3 OUT", "5V0": "5V0 MEASURE ONLY"}
FIXTURE_NETS = ["3V3", "CHIP_PU", "BOOT", "GND", "U0RXD", "U0TXD"]      # one row, 2.54 mm grid, from the left, seen from the front


@dataclass
class Part:
    ref: str
    value: str
    footprint: str
    fields: dict[str, str]
    path: str
    sheetname: str
    sheetfile: str
    attrs: set[str]
    pins: dict[str, str] = field(default_factory=dict)      # pad -> full net name


@dataclass
class Place:
    ref: str
    x: float
    y: float
    rot: float
    side: str
    block: str
    why: str


def sexpr(text: str) -> list:
    """The netlist as nested lists."""
    out: list = []
    stack = [out]
    for m in re.finditer(r'\(|\)|"((?:[^"\\]|\\.)*)"|[^\s()]+', text):
        tok = m.group(0)
        if tok == "(":
            new: list = []
            stack[-1].append(new)
            stack.append(new)
        elif tok == ")":
            stack.pop()
        else:
            stack[-1].append(m.group(1).replace('\\"', '"').replace("\\\\", "\\") if m.group(1) is not None else tok)
    return out[0]


def sub(node: list, key: str) -> list[list]:
    return [n for n in node if isinstance(n, list) and n and n[0] == key]


def one(node: list, key: str, default: str = "") -> str:
    found = sub(node, key)
    return found[0][1] if found and len(found[0]) > 1 else default


def read_netlist(path: Path = NETLIST) -> dict[str, Part]:
    root = sexpr(path.read_text(encoding="utf-8"))
    parts: dict[str, Part] = {}
    for c in sub(sub(root, "components")[0], "comp"):
        props = {one(p, "name"): one(p, "value") for p in sub(c, "property")}
        fields = {one(f, "name"): (f[2] if len(f) > 2 and isinstance(f[2], str) else "") for f in sub(sub(c, "fields")[0], "field")} if sub(c, "fields") else {}
        sheet = sub(c, "sheetpath")[0]
        attrs = {k for k in props if k in ("exclude_from_bom", "exclude_from_pos_files", "exclude_from_board", "dnp")}
        parts[one(c, "ref")] = Part(one(c, "ref"), one(c, "value"), one(c, "footprint"),
                                    {k: v for k, v in fields.items() if k not in ("Footprint", "Datasheet", "Description")}
                                    | {"Datasheet": one(c, "datasheet"), "Description": one(c, "description")},
                                    one(sheet, "tstamps") + one(c, "tstamps"), props.get("Sheetname", ""), props.get("Sheetfile", ""), attrs)
    for n in sub(sub(root, "nets")[0], "net"):
        for node in sub(n, "node"):
            parts[one(node, "ref")].pins[one(node, "pin")] = one(n, "name")
    return parts


def short(net: str) -> str:
    """/audio/SPK_P -> SPK_P"""
    return net.rsplit("/", 1)[-1] if net.startswith("/") else net


def read_table(path: Path = TABLE) -> dict[str, Place]:
    out: dict[str, Place] = {}
    with path.open(encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            if r["ref"] in out:
                raise ValueError(f"{r['ref']} is twice in {path.name}")
            if r["side"] not in ("F", "B"):
                raise ValueError(f"{r['ref']}: side {r['side']}")
            out[r["ref"]] = Place(r["ref"], float(r["x"]), float(r["y"]), float(r["rot"]), r["side"], r["block"], r["why"])
    return out


# ---------------------------------------------------------------- shapes that follow from the numbers above
def antenna(u1: tuple[float, float]) -> tuple[float, float, float, float]:
    x, y = u1
    top = y - MODULE_L / 2
    return x - MODULE_W / 2, top, x + MODULE_W / 2, top + ANT_L


def display(j2: tuple[float, float]) -> dict[str, tuple[float, float, float, float]]:
    """Panel and tail as boxes (x0, y0, x1, y1). The panel is turned by 180 degrees: tail up, into J2."""
    x, y = j2
    end = y + J2_REAR + (J2_DEPTH - J2_INSERT)          # end of the tail in the connector
    edge = end + TAIL_SPAN                              # upper edge of the panel
    left = x - DISP_W / 2
    return {"panel": (left, edge, left + DISP_W, edge + DISP_L),
            "active": (left + ACTIVE[0], edge + DISP_L - ACTIVE[2] - ACTIVE[1], left + DISP_W - ACTIVE[0], edge + DISP_L - ACTIVE[2]),
            "tail": (x - TAIL_W / 2, end, x + TAIL_W / 2, edge),
            "wide": (x - WIDE_W / 2, edge - WIDE_TO, x + WIDE_W / 2, edge - WIDE_FROM)}


def plug(j1: tuple[float, float]) -> tuple[float, float, float, float]:
    x, y = j1
    face = y - J1_EDGE
    return x - PLUG_W / 2, face - 30.0, x + PLUG_W / 2, face


def speaker() -> tuple[float, float, float, float]:
    x, y = SPK_AT
    return x - SPK_FRAME / 2, y - SPK_FRAME / 2, x + SPK_FRAME / 2, y + SPK_FRAME / 2


def box_gap(a: tuple, b: tuple) -> float:
    """Shortest distance between two boxes, 0 when they touch."""
    dx = max(a[0] - b[2], b[0] - a[2], 0.0)
    dy = max(a[1] - b[3], b[1] - a[3], 0.0)
    return (dx * dx + dy * dy) ** 0.5
