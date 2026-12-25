#!/usr/bin/env python3
"""The case of the UPI soundbox: two printed parts (body, base) and one laser-cut window. Also a jig for engraving the key tops.

    python soundbox_case.py            build everything and write output/

Two frames are used, both in mm:
  Board frame  x to the right, y up from the keypad end to the display end, z out of the board towards the user.
               z = 0 is the front surface of the board. The body and the window are built here.
  Table frame  the same x; y goes from the shopkeeper to the customer; z is up. z = 0 is the top of the base floor.
               The base is built here.
to_table() turns the first into the second. Board positions come from board.json (see board_input.py).
"""

from __future__ import annotations

import json
import math
from pathlib import Path

import cadquery as cq

HERE = Path(__file__).resolve().parent
OUTPUT = HERE / "output"
BOARD = json.loads((HERE / "board.json").read_text(encoding="utf-8"))
M = BOARD["mechanics"]

# ====================================================================== parameters: shape of the case
TILT = 20.0                    # face of the case against the counter, degrees
UNDERCUT = 3.0                 # the rear wall leans in towards the counter, degrees, so that drops fall free
WALL = 2.8                     # side walls, front wall, rear wall
WALL_MIN = 2.4                 # nothing that closes the case may be thinner
FACE_Z = 9.0                   # outer face over the board. The board allows 8 to 9: the key tops then stand out 1 mm
ROOF = 3.0                     # thickness of the face behind the window (over the module and the cable bay)
BOARD_GAP = 1.0                # board edge to the inside of the walls
BOARD_LIFT = 4.0               # height of the lower board edge over the base floor
LIP_Y = 206.0                  # rear edge of the face, measured from the lower board edge. Sets the depth of the cable bay
LIP = 4.0                      # the face stands out over the rear wall like a small roof
LIP_T = 4.5                    # thickness of that roof edge
CORNER_FRONT, CORNER_REAR = 7.0, 14.0        # outer radii. The front one is limited by the 2 mm radius of the board
EDGE = 1.5                     # 45 degree chamfer around the face: prints without support
FLOOR = 3.0                    # base plate
BASE_GAP = 0.35                # base plate to the body, all round
LEDGE = 0.8                    # ledge at the front that the base rests under. More would stop the board going in
RIM_DROP = 0.5                 # the body ends this much below the base plate: drip edge

# ====================================================================== parameters: window and display
WINDOW_T = 1.5                 # polycarbonate sheet, hard coat outside, printed black on the back
WINDOW_TAPE = 0.4              # acrylic foam tape
WINDOW_GAP = 0.25              # around the window
WINDOW_X = (0.0, 90.0)         # recess for the window, board coordinates
WINDOW_TOP = 11.5              # upper edge, board y (down)
WINDOW_R = 4.0
DISPLAY_GASKET = 0.5           # soft foam frame between the panel and the case, pressed
POCKET_X, POCKET_Y = 0.8, 0.4  # panel to its stops. Sideways 0.8, because the tail may sit 0.5 off centre
VIEW_SIDE, VIEW_TOP, VIEW_BOTTOM = 1.3, 1.3, 0.75      # opening in the ledge, larger than the active area by this
INK_MARGIN = 0.6               # clear area of the window, larger than the active area by this
TAIL_OPENING = (7.5, 14.5, 48.5, 32.4)       # free room over the display tail and its parts (board x0, y0, x1, y1)
RIB_Z = 2.0                    # stops for the panel reach down to this height over the board
LED_HOLE = 3.0                 # light channel over the power LED
LED_TUBE = 8.0

# ====================================================================== parameters: keys and drip channels
KEY_HOLE = 13.0                # square hole: 0.5 around a 12 mm key top. The maker's 12.2 +0.05 cannot be printed
KEY_RIM = 1.2                  # raised rim around every key hole, three lines of a 0.4 mm nozzle
CHANNEL_SIDE = 3.0             # drip channel left and right of the keypad
CHANNEL_Z = FACE_Z - WINDOW_T - WINDOW_TAPE  # bottom of the channels: same level as the window recess
FACE_IN = CHANNEL_Z - WALL_MIN               # inner side of the face

# ====================================================================== parameters: screws. One size only
SCREW_L = 6.0                  # M3 x 6, button head with flange, ISO 7380-2
SCREW_D, SCREW_HEAD_D, SCREW_HEAD_H = 3.0, 6.9, 1.65
SCREW_HOLE = 3.4
INSERT_HOLE = 4.0              # brass heat-set insert M3, 3 to 4 mm long, about 4.6 outside
INSERT_L, INSERT_OD = 4.0, 4.6
BOSS_D = 9.0
BOSS_TIP_D, BOSS_TIP_H = 7.0, 0.6            # the board keeps a 7 mm circle free around each hole
BOARD_SCREW_DEPTH = 4.7        # hole over the board. Screw tip at 4.45, at most 4.6
BASE_SCREWS = ((28.2, 174.7), (61.8, 174.7))  # table frame x, y. Only at the rear: bosses at the side walls would stop the board going in
BASE_BOSS_DEPTH, BASE_BOSS_H = 5.0, 7.4
BASE_BOSS_W = 8.8
BASE_BOSS_SLOPE = 2.4          # the bosses grow out of the rear wall this steeply, so they print without support

# ====================================================================== parameters: speaker, Visaton FRS 7
SPEAKER_X = 45.0
SPEAKER_Y = 135.0              # table frame. The magnet needs room under the board
SPEAKER_PAD = 3.4              # raised pad under the frame
SPEAKER_FRAME, SPEAKER_DEPTH, SPEAKER_FLANGE = 66.5, 32.0, 3.5
SPEAKER_MAGNET_D, SPEAKER_BASKET_D, SPEAKER_OPENING = 60.0, 62.0, 61.0
SPEAKER_HOLES = 75.5
SPEAKER_CONE_RIM = 3.0         # the cone lies this deep in the frame
GRILLE_D, GRILLE_SLOT, GRILLE_BAR = 60.0, 3.0, 2.4

# ====================================================================== parameters: base as a tray
FLANGE_T, FLANGE_H = 2.4, 15.0               # side walls of the base, inside the body: stiffness between hook and screws
FLANGE_FREE = 2.8              # flange to the back of the board

# ====================================================================== parameters: keypad posts in the base
POST_GAP = 0.2                 # post to the back of the board
POST_RIB = 2.4
POST_RIB_Z = -5.5              # the ribs between the posts stay under the key pins

# ====================================================================== parameters: cable bay, tie
BAY_X = (34.9, 55.1)           # inside of the bay, on the middle of the case. Right wall: keeps the cable 15 mm from the antenna
BAY_WALL = 2.4
USB_OPENING = (13.35, 7.5, 3.2)              # width, height, radius: plug body 12.35 x 6.5 plus 0.5 all round
BULKHEAD_GAP = 0.6             # board edge to the wall with the USB opening
TIE_TUNNEL = (4.2, 1.8)        # for a cable tie up to 3.6 x 1.3
TIE_BLOCK = (12.0, 10.0, 2.4)  # width, height, thickness in front of the tunnel
TIE_TOP_Z = -18.5

# ====================================================================== parameters: strut behind the USB socket, part of the base
STRUT_X = 5.4                  # width at the board: fits between the soldered pegs of the socket
STRUT_FOOT = 16.0              # width at the floor
STRUT_Y = (170.0, 176.5)       # where it stands under the board, from the lower board edge
STRUT_GAP = 0.3                # to the back of the board
STRUT_T = 2.6

# ====================================================================== parameters: vents, drains, feet
VENT_W, VENT_L = 2.5, 3.4     # short: only so far down as the roof edge keeps drops out
VENT_X = (12.0, 17.5, 23.0, 28.5, 61.5, 67.0, 72.5, 78.0)  # slots in the rear wall, under the roof edge
VENT_Z = 0.8                   # middle of the slots, board frame
INLET_X = (3.2, 8.1, 81.9, 86.8)             # slots in the floor beside the speaker
INLET_Y = ((104.0, 123.0), (126.0, 145.0))
DRAIN_D, DRAIN_X, DRAIN_Y = 3.0, (31.0, 38.0, 52.0, 59.0), 6.0
FOOT_W, FOOT_H = 20.6, 7.6     # 3M Bumpon SJ5023, polyurethane, self-adhesive
FEET = ((13.6, 14.6), (76.4, 14.6), (13.6, 166.4), (76.4, 166.4))

# ====================================================================== parameters: fields for labels. Blank: no lettering is built in
# On the roof edge above the display, board frame x0, y0, x1, y1. To be read by the customer.
LABELS_FRONT = {"BHIM UPI logo": (4.0, 174.0, 43.5, 184.0), "logo of the payment provider": (46.5, 174.0, 86.0, 184.0),
                "Scan & Pay with any UPI app": (6.0, 187.5, 84.0, 197.0)}
LABEL_DEPTH, LABEL_R = 0.4, 1.5
LABEL_UNDER = (19.0, 46.0, 71.0, 78.0)       # smooth field under the base, table frame. Only a thin groove around it
GROOVE = (0.8, 0.4)            # width and depth of the marks under the base

# ====================================================================== parameters: engraving of the key tops
# engraved into the key tops, SW1 to SW16, as in KEY_MAP of firmware/components/keypad/src/sb_keypad.c
KEY_LEGENDS = ("1", "2", "3", "CLR", "4", "5", "6", "X", "7", "8", "9", "MENU", ".", "0", "RPT", "OK")
JIG_POCKET, JIG_DEPTH, JIG_FLOOR, JIG_EDGE = 12.35, 4.0, 2.4, 6.0      # holds the 16 key tops while they are engraved

# ====================================================================== what follows from the board
W, H, T = M["board"]["width"], M["board"]["height"], M["board"]["thickness"]
KEYS = [tuple(M["keys"]["at"][f"SW{n}"]) for n in range(1, 17)]
KEY_X, KEY_Y = sorted({k[0] for k in KEYS}), sorted({k[1] for k in KEYS})
PITCH = KEY_X[1] - KEY_X[0]
ISLAND = KEY_HOLE + 2 * KEY_RIM
PANEL, ACTIVE = M["display"]["panel"], M["display"]["active_area"]
PANEL_T, PANEL_PIN = 2.39, 1.0
PANEL_FRONT = FACE_IN - DISPLAY_GASKET
PANEL_BACK = PANEL_FRONT - PANEL_T
USB_X, USB_Z = M["usb"]["axis_x"], M["usb"]["axis_z"]
SCREWS = M["screws"]["at"]
OUT_X = (-BOARD_GAP - WALL, W + BOARD_GAP + WALL)
OUT_FRONT = -BOARD_GAP - WALL
LEAN = TILT + UNDERCUT         # rear wall against the print direction
WINDOW_BOTTOM = KEY_Y[0] - ISLAND / 2 - (PITCH - ISLAND) * 0.65     # lower edge of the window; below it the first channel
CHANNEL_TOP_END = KEY_Y[0] - ISLAND / 2
FIELD_X = (KEY_X[0] - ISLAND / 2 - CHANNEL_SIDE, KEY_X[-1] + ISLAND / 2 + CHANNEL_SIDE)
DEEP = 95.0                    # longer than the case is high


# ====================================================================== helpers
def up(y: float) -> float:
    """Board y (down from the upper edge) to the board frame (up from the lower edge)."""
    return H - y


def to_table(s: cq.Workplane) -> cq.Workplane:
    return s.rotate((0, 0, 0), (1, 0, 0), TILT).translate((0, 0, BOARD_LIFT))


def to_board(s: cq.Workplane) -> cq.Workplane:
    return s.translate((0, 0, -BOARD_LIFT)).rotate((0, 0, 0), (1, 0, 0), -TILT)


def table_point(y: float, z: float) -> tuple[float, float]:
    """(y, z) of the board frame as (y, z) of the table frame."""
    c, s = math.cos(math.radians(TILT)), math.sin(math.radians(TILT))
    return y * c - z * s, BOARD_LIFT + y * s + z * c


def box(x0: float, y0: float, z0: float, x1: float, y1: float, z1: float) -> cq.Workplane:
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def outline(x0: float, y0: float, x1: float, y1: float, r_front: float, r_rear: float) -> cq.Workplane:
    """Rectangle with one radius at the front corners and another one at the rear corners."""
    k = math.sqrt(0.5)
    f, r = r_front, r_rear
    return (cq.Workplane("XY").moveTo(x0 + f, y0).lineTo(x1 - f, y0)
            .threePointArc((x1 - f + f * k, y0 + f - f * k), (x1, y0 + f)).lineTo(x1, y1 - r)
            .threePointArc((x1 - r + r * k, y1 - r + r * k), (x1 - r, y1)).lineTo(x0 + r, y1)
            .threePointArc((x0 + r - r * k, y1 - r + r * k), (x0, y1 - r)).lineTo(x0, y0 + f)
            .threePointArc((x0 + f - f * k, y0 + f - f * k), (x0 + f, y0)).close())


def plate(b: tuple, z0: float, z1: float, r: float = 0.0) -> cq.Workplane:
    """Box from board coordinates (x0, y0, x1, y1; y down), corners rounded with r."""
    x0, x1, y0, y1 = b[0], b[2], up(b[3]), up(b[1])
    s = box(x0, y0, z0, x1, y1, z1)
    return s.edges("|Z").fillet(r) if r else s


def rod(x: float, y: float, z0: float, z1: float, d: float) -> cq.Workplane:
    return cq.Workplane("XY").circle(d / 2).extrude(z1 - z0).translate((x, y, z0))


def shell(inset: float, z_top: float, rear_gap: float = 0.0) -> cq.Workplane:
    """Solid inside the walls (inset 0 = outer surface), from z_top down. Straight at the front and the sides,
    leaning at the rear."""
    x0, x1, y0 = OUT_X[0] + inset, OUT_X[1] - inset, OUT_FRONT + inset
    deep = DEEP + max(z_top, 0.0)
    straight = outline(x0, y0, x1, LIP_Y + 80, max(CORNER_FRONT - inset, 1.0), 1.0).extrude(-deep).translate((0, 0, z_top))
    t = math.tan(math.radians(LEAN))
    y_rear = LIP_Y - LIP - inset / math.cos(math.radians(LEAN)) - rear_gap + (z_top - (FACE_Z - LIP_T)) * t
    wire = outline(x0, -80, x1, y_rear, 1.0, CORNER_REAR - inset).wires().val()
    leaning = cq.Solid.extrudeLinear(wire, [], cq.Vector(0, -deep * t, -deep)).translate(cq.Vector(0, 0, z_top))
    return straight.intersect(cq.Workplane(obj=leaning))


# ====================================================================== body
def build_body() -> cq.Workplane:
    # outer form: a thick face with a chamfered edge, and the walls under it
    face = outline(OUT_X[0], OUT_FRONT, OUT_X[1], LIP_Y, CORNER_FRONT, CORNER_REAR + 2).extrude(-LIP_T).translate((0, 0, FACE_Z))
    face = face.faces(">Z").edges().chamfer(EDGE)
    body = shell(0.0, FACE_Z - LIP_T + 0.01).union(face)
    below = box(-50, -100, -DEEP * 2, W + 50, 400, -FLOOR - RIM_DROP)
    body = body.cut(to_board(below))

    # inside: thick face at the keys and the window, thinner over the module and the bay
    body = body.cut(shell(WALL, FACE_IN))
    roof_from = up(WINDOW_TOP - WINDOW_GAP - WALL_MIN)
    body = body.cut(shell(WALL, FACE_Z - ROOF).intersect(box(-50, roof_from, -5, W + 50, 400, FACE_Z)))

    # cable bay behind the board: closed box in the rear wall, open to the rear only
    y_in, y_out = H + BULKHEAD_GAP, H + BULKHEAD_GAP + BAY_WALL
    room = shell(0.05, FACE_Z - ROOF + 0.05).cut(to_board(below))
    body = body.union(room.intersect(box(BAY_X[0] - BAY_WALL, y_in, -DEEP, BAY_X[1] + BAY_WALL, 300, FACE_Z - ROOF + 0.05)))
    bay = box(BAY_X[0], y_out, -DEEP, BAY_X[1], 300, FACE_Z - ROOF).edges("|Z and <Y").fillet(0.6)
    body = body.cut(bay)
    w, h, r = USB_OPENING
    body = body.cut(box(USB_X - w / 2, y_in - 1, USB_Z - h / 2, USB_X + w / 2, y_out + 1, USB_Z + h / 2).edges("|Y").fillet(r))

    # anchor for the cable tie on the wall of the bay
    tw, tt = TIE_TUNNEL
    bw, bh, bt = TIE_BLOCK
    y1 = y_out + tt + bt
    tie = (cq.Workplane("YZ").polyline([(y_out - 0.5, TIE_TOP_Z + tt + bt + 0.5), (y1, TIE_TOP_Z), (y1, TIE_TOP_Z - bh), (y_out - 0.5, TIE_TOP_Z - bh)])
           .close().extrude(bw).translate((USB_X - bw / 2, 0, 0)))
    tie = tie.cut(box(USB_X - bw, y_out, TIE_TOP_Z - bh / 2 - tw / 2 - 0.4, USB_X + bw, y_out + tt, TIE_TOP_Z - bh / 2 + tw / 2 - 0.4))
    body = body.union(tie)

    # vents in the rear wall, square to the wall, so they fall outwards
    y_mid = LIP_Y - LIP - WALL / 2 - (FACE_Z - LIP_T - VENT_Z) * math.tan(math.radians(LEAN))
    slot = cq.Workplane("XY").box(VENT_W, 14, VENT_L).edges("|Y").fillet(VENT_W / 2 - 0.05).rotate((0, 0, 0), (1, 0, 0), -LEAN)
    for x in VENT_X:
        body = body.cut(slot.translate((x, y_mid, VENT_Z)))

    # window recess, drip channels, key holes
    rim_x = (WINDOW_X[0], WINDOW_X[1])
    body = body.cut(plate((rim_x[0], WINDOW_TOP - WINDOW_GAP, rim_x[1], CHANNEL_TOP_END), CHANNEL_Z, FACE_Z + 1, WINDOW_R))
    field = plate((FIELD_X[0], CHANNEL_TOP_END - 1, FIELD_X[1], H + 20), CHANNEL_Z, FACE_Z + 1)
    for x, y in KEYS:
        low = y + ISLAND / 2 if y != KEY_Y[-1] else H + 30       # the lowest islands reach the front edge
        field = field.cut(plate((x - ISLAND / 2, y - ISLAND / 2, x + ISLAND / 2, low), CHANNEL_Z - 1, FACE_Z + 2, 1.8))
    body = body.cut(field)
    # the lower corners of the recess slope towards the channels, so no liquid stays there
    for a, b in ((WINDOW_X[0] - 0.5, FIELD_X[0]), (WINDOW_X[1] + 0.5, FIELD_X[1])):
        corner = (cq.Workplane("XY").polyline([(a, up(WINDOW_BOTTOM + WINDOW_GAP)), (b, up(CHANNEL_TOP_END)), (b, up(CHANNEL_TOP_END + 1)), (a, up(CHANNEL_TOP_END + 1))])
                  .close().extrude(FACE_Z - FACE_IN).translate((0, 0, FACE_IN)))
        body = body.union(corner)
    for x, y in KEYS:
        body = body.cut(plate((x - KEY_HOLE / 2, y - KEY_HOLE / 2, x + KEY_HOLE / 2, y + KEY_HOLE / 2), 0, FACE_Z + 1, 0.8))

    # openings in the ledge under the window: picture, tail, power light
    view = (ACTIVE[0] - VIEW_SIDE, ACTIVE[1] - VIEW_TOP, ACTIVE[2] + VIEW_SIDE, ACTIVE[3] + VIEW_BOTTOM)
    body = body.cut(plate(view, 0, CHANNEL_Z + 0.5, 1.0)).cut(plate(TAIL_OPENING, 0, CHANNEL_Z + 0.5, 2.0))

    # stops around the panel
    px0, py0, px1, py1 = PANEL
    gap = (PITCH - 2 * 7.2) / 2 + 0.3                              # free width between two switches with their pins
    stops = [(-BOARD_GAP - 0.5, py0, px0 - POCKET_X, py1),
             (px1 + POCKET_X, py0 + 5, px1 + POCKET_X + 2.6, py1 - 5),
             (px0, py0 - POCKET_Y - 2.6, 16.5, py0 - POCKET_Y), (39.5, py0 - POCKET_Y - 2.6, px1 - 0.5, py0 - POCKET_Y)]
    stops += [((a + b) / 2 - gap, py1 + POCKET_Y, (a + b) / 2 + gap, py1 + POCKET_Y + 2.6) for a, b in zip(KEY_X, KEY_X[1:]) if b < px1]
    for s in stops:
        body = body.union(plate(s, RIB_Z, FACE_IN + 0.1))

    # light channel
    lx, ly = BOARD["power_led"]
    body = body.union(rod(lx, up(ly), 1.6, FACE_IN + 0.1, LED_TUBE)).cut(rod(lx, up(ly), 0, CHANNEL_Z + 0.5, LED_HOLE))

    # six bosses for the board
    inside = shell(WALL - 0.3, FACE_Z)
    for x, y in SCREWS.values():
        boss = rod(x, up(y), BOSS_TIP_H, FACE_IN + ROOF / 2, BOSS_D).union(rod(x, up(y), 0, BOSS_TIP_H + 0.1, BOSS_TIP_D))
        body = body.union(boss.intersect(inside)).cut(rod(x, up(y), -1, BOARD_SCREW_DEPTH, INSERT_HOLE))

    # two bosses for the base, growing out of the rear wall
    y_wall = table_point(LIP_Y, 0)[0]
    for x, y in BASE_SCREWS:
        y0 = y - BASE_BOSS_W / 2
        web = (cq.Workplane("YZ").polyline([(y_wall, 0), (y0, 0), (y0, BASE_BOSS_H), (y_wall, BASE_BOSS_H + (y_wall - y0) * BASE_BOSS_SLOPE)]).close()
               .extrude(BASE_BOSS_W / 2, both=True).translate((x, 0, 0)))
        body = body.union(to_board(web).intersect(shell(WALL / 2, FACE_IN))).cut(to_board(rod(x, y, -1, BASE_BOSS_DEPTH, INSERT_HOLE)))

    # small ledge at the front: the base plate cannot be pushed in there
    y0 = table_point(-BOARD_GAP, (0 - BOARD_LIFT) / math.cos(math.radians(TILT)))[0]
    ledge = cq.Workplane("YZ").polyline([(y0 - 1.2, 0), (y0 + LEDGE, 0), (y0 - 1.2, 2.0 + LEDGE)]).close().extrude(W - 30).translate((15, 0, 0))
    body = body.union(to_board(ledge))

    # shallow fields for labels
    for x0, y0, x1, y1 in LABELS_FRONT.values():
        body = body.cut(box(x0, y0, FACE_Z - LABEL_DEPTH, x1, y1, FACE_Z + 1).edges("|Z").fillet(LABEL_R))
    return body


# ====================================================================== base (table frame)
def build_base() -> cq.Workplane:
    slab = box(-50, -60, -FLOOR, W + 50, 400, 0)
    base = to_table(shell(WALL + BASE_GAP, 40.0)).intersect(slab)

    # side walls of the tray, up to just under the board
    under_board = to_table(box(-50, -100, -DEEP, W + 50, 400, -T - FLANGE_FREE))
    core = box(-BOARD_GAP + BASE_GAP + FLANGE_T, -60, -10, W + BOARD_GAP - BASE_GAP - FLANGE_T, 400, 60)
    tray = to_table(shell(WALL + BASE_GAP, 40.0)).intersect(box(-50, 8, -0.5, W + 50, table_point(H, 0)[0] - 6, FLANGE_H)).intersect(under_board).cut(core)
    base = base.union(tray)

    # keypad posts, joined by ribs that run with the drain direction
    back = -T - POST_GAP
    above = box(-50, -60, -0.5, W + 50, 400, 200)
    xs, ys = sorted({p[0] for p in M["posts_behind_keypad"]["at"]}), sorted({up(p[1]) for p in M["posts_behind_keypad"]["at"]})
    d = M["posts_behind_keypad"]["diameter"]
    for x in xs:
        rib = box(x - POST_RIB / 2, ys[0] - 6, -DEEP, x + POST_RIB / 2, ys[-1] + 6, POST_RIB_Z)
        for y in ys:
            rib = rib.union(rod(x, y, -DEEP, back, d))
        base = base.union(to_table(rib).intersect(above))

    # speaker
    half = SPEAKER_FRAME / 2 + 1.5
    pad = box(SPEAKER_X - half, SPEAKER_Y - half, -0.5, SPEAKER_X + half, SPEAKER_Y + half, SPEAKER_PAD).edges("|Z").fillet(6.0)
    base = base.union(pad).cut(rod(SPEAKER_X, SPEAKER_Y, 0, SPEAKER_PAD + 1, SPEAKER_OPENING))
    grille = cq.Workplane("XY").circle(GRILLE_D / 2).extrude(FLOOR + 2).translate((SPEAKER_X, SPEAKER_Y, -FLOOR - 1))
    pitch, n = GRILLE_SLOT + GRILLE_BAR, int(GRILLE_D / 2 / (GRILLE_SLOT + GRILLE_BAR)) + 1
    bars = None
    for i in range(-n, n + 1):
        x = SPEAKER_X + (i + 0.5) * pitch
        bar = box(x - GRILLE_BAR / 2, SPEAKER_Y - 40, -FLOOR - 2, x + GRILLE_BAR / 2, SPEAKER_Y + 40, 2)
        bars = bar if bars is None else bars.union(bar)
    for y in (-GRILLE_D / 6, GRILLE_D / 6):
        bars = bars.union(box(SPEAKER_X - 40, SPEAKER_Y + y - GRILLE_BAR / 2, -FLOOR - 2, SPEAKER_X + 40, SPEAKER_Y + y + GRILLE_BAR / 2, 2))
    base = base.cut(grille.cut(bars))
    for x, y in speaker_screws():
        base = base.cut(rod(x, y, SPEAKER_PAD - INSERT_L, SPEAKER_PAD + 1, INSERT_HOLE))

    # strut behind the USB socket: takes the push and the weight of plug and cable. It leans past the magnet
    a, b = (table_point(y, -T - STRUT_GAP) for y in STRUT_Y)
    mag = SPEAKER_Y + SPEAKER_MAGNET_D / 2 + 2.6
    front = [(mag + 2.6, -0.5), (mag, SPEAKER_PAD + SPEAKER_DEPTH + 2.0), a]
    rear = [b, (mag + 7.0, 30.0), (mag + 9.5, -0.5)]
    web = cq.Workplane("YZ").polyline(front + rear).close().extrude(STRUT_X / 2, both=True)
    skin = [rear[0], rear[1], rear[2], (rear[2][0] - STRUT_T, -0.5), (rear[1][0] - STRUT_T, 30.0), (rear[0][0] - STRUT_T, rear[0][1] - 1.0)]
    wings = cq.Workplane("YZ").polyline(skin).close().extrude(STRUT_FOOT / 2, both=True)
    shape = cq.Workplane("XZ").polyline([(-STRUT_FOOT / 2, -1), (STRUT_FOOT / 2, -1), (STRUT_X / 2, b[1] - 6), (STRUT_X / 2, b[1] + 5), (-STRUT_X / 2, b[1] + 5), (-STRUT_X / 2, b[1] - 6)]).close().extrude(-400)
    base = base.union(web.union(wings.intersect(shape)).translate((USB_X, 0, 0)))

    # base screws, vents, drains, marks for the feet
    for x, y in BASE_SCREWS:
        base = base.cut(rod(x, y, -FLOOR - 1, 1, SCREW_HOLE)).cut(rod(x, y, -FLOOR - 1, -WALL_MIN, SCREW_HEAD_D + 0.5))
    for x in INLET_X:
        for y0, y1 in INLET_Y:
            base = base.cut(box(x - VENT_W / 2, y0, -FLOOR - 1, x + VENT_W / 2, y1, 1).edges("|Z").fillet(VENT_W / 2 - 0.05))
    for x in DRAIN_X:
        base = base.cut(rod(x, DRAIN_Y, -FLOOR - 1, 1, DRAIN_D))
    # marks for the feet and the label field: thin grooves, the field itself stays as smooth as the printer bed
    w, d = GROOVE
    marks = [(x - FOOT_W / 2, y - FOOT_W / 2, x + FOOT_W / 2, y + FOOT_W / 2) for x, y in FEET] + [LABEL_UNDER]
    for x0, y0, x1, y1 in marks:
        base = base.cut(box(x0 - w, y0 - w, -FLOOR - 1, x1 + w, y1 + w, -FLOOR + d).cut(box(x0, y0, -FLOOR - 2, x1, y1, 1)))
    return base


def speaker_screws() -> list[tuple[float, float]]:
    a = SPEAKER_HOLES / 2 * math.sqrt(0.5)
    return [(SPEAKER_X + i * a, SPEAKER_Y + j * a) for i in (-1, 1) for j in (-1, 1)]


def build_jig() -> cq.Workplane:
    """Holds the 16 key tops on the keypad grid, faces up, while they are engraved. Holes from below push them out."""
    x0, x1, y0, y1 = KEY_X[0], KEY_X[-1], up(KEY_Y[-1]), up(KEY_Y[0])
    e = JIG_POCKET / 2 + JIG_EDGE
    jig = box(x0 - e, y0 - e, 0, x1 + e, y1 + e, JIG_FLOOR + JIG_DEPTH).edges("|Z").fillet(3.0)
    for x, y in KEYS:
        jig = jig.cut(plate((x - JIG_POCKET / 2, y - JIG_POCKET / 2, x + JIG_POCKET / 2, y + JIG_POCKET / 2), JIG_FLOOR, 20)).cut(rod(x, up(y), -1, 5, 6.0))
    # one cut corner at key 1
    a, b = x0 - e, y1 + e
    return jig.cut(cq.Workplane("XY").polyline([(a - 1, b + 1), (a + 7, b + 1), (a - 1, b - 7)]).close().extrude(20))


# ====================================================================== window
def window_size() -> tuple[float, float, float, float]:
    return WINDOW_X[0] + WINDOW_GAP, WINDOW_TOP, WINDOW_X[1] - WINDOW_GAP, WINDOW_BOTTOM


def clear_area() -> tuple[float, float, float, float]:
    return ACTIVE[0] - INK_MARGIN, ACTIVE[1] - INK_MARGIN, ACTIVE[2] + INK_MARGIN, ACTIVE[3] + INK_MARGIN


def build_window() -> cq.Workplane:
    return plate(window_size(), FACE_Z - WINDOW_T, FACE_Z, WINDOW_R - WINDOW_GAP)


# ====================================================================== everything that is bought. Board frame, except where noted
def build_bought() -> dict[str, cq.Workplane]:
    out: dict[str, cq.Workplane] = {}
    pts = [(x, up(y)) for x, y in M["board"]["outline"]]
    board = cq.Workplane("XY").polyline(pts).close().extrude(-T)
    for x, y in ((0, 0), (W, 0)):
        corner = box(x - 2, y, -T - 1, x + 2, y + 2, 1)
        board = board.cut(corner.cut(rod(2 if x == 0 else W - 2, 2, -T - 2, 2, 4)).intersect(box(0, 0, -5, W, 2, 5)))
    for x, y in SCREWS.values():
        board = board.cut(rod(x, up(y), -5, 5, M["screws"]["hole"]))
    out["board"] = board
    small, tall = None, {}
    for p in BOARD["parts"]:
        if p["ref"].startswith("SW"):
            continue
        z = (0.0, p["height"]) if p["side"] == "F" else (-T - p["height"], -T)
        b = plate(p["box"], *z)
        if p["ref"] in ("J1", "J2", "J3", "U1"):
            tall[p["ref"]] = b
        else:
            small = b if small is None else small.add(b)
    out.update(tall)
    out["small parts"] = small
    switches, pins, caps = None, None, None
    for x, y in KEYS:
        sw = box(x - 6, up(y) - 6, 0, x + 6, up(y) + 6, 3.55).union(rod(x, up(y), 0, 4.3, 7.1)).union(box(x - 1.9, up(y) - 1.9, 0, x + 1.9, up(y) + 1.9, 7.3))
        pin = box(x - 1.3, up(y) + 6.5, -3.5, x + 1.3, up(y) + 7.05, 3.55)
        for dx in (-6.9, 6.0):
            for dy in (-3.0, 2.0):
                pin = pin.union(box(x + dx, up(y) + dy, -3.5, x + dx + 0.9, up(y) + dy + 1.0, 2.0))
        cap = box(x - 6, up(y) - 6, 4.5, x + 6, up(y) + 6, 10.0).edges("|Z").fillet(0.5).cut(box(x - 2.2, up(y) - 2.2, 4, x + 2.2, up(y) + 2.2, 7.5))
        switches = sw if switches is None else switches.add(sw)
        pins = pin if pins is None else pins.add(pin)
        caps = cap if caps is None else caps.add(cap)
    out["switches"], out["switch pins"], out["key tops"] = switches, pins, caps
    out["panel"] = plate(PANEL, PANEL_BACK, PANEL_FRONT)
    pn = None
    for x in (PANEL[0] + 0.49, PANEL[2] - 0.49):
        for y in (PANEL[1] + 0.49, PANEL[3] - 0.49):
            r = rod(x, up(y), PANEL_BACK - PANEL_PIN, PANEL_BACK, 0.97)
            pn = r if pn is None else pn.add(r)
    out["panel pins"] = pn
    out["screws, board"] = _many([screw_up().translate((x, up(y), -T)) for x, y in SCREWS.values()])
    out["inserts, board"] = _many([insert().translate((x, up(y), 0.1)) for x, y in SCREWS.values()])
    out["plug, straight"] = plug_straight()
    out["plug, angled"] = plug_angled()
    # table frame parts, turned into the board frame
    out["speaker"] = to_board(speaker())
    out["screws, base"] = to_board(_many([screw_up().translate((x, y, -WALL_MIN)) for x, y in BASE_SCREWS]))
    out["inserts, base"] = to_board(_many([insert().translate((x, y, 0.1)) for x, y in BASE_SCREWS]))
    top = SPEAKER_PAD + SPEAKER_FLANGE
    out["screws, speaker"] = to_board(_many([screw_up().rotate((0, 0, 0), (1, 0, 0), 180).translate((x, y, top)) for x, y in speaker_screws()]))
    out["inserts, speaker"] = to_board(_many([insert().translate((x, y, SPEAKER_PAD - INSERT_L + 0.9)) for x, y in speaker_screws()]))
    out["feet"] = to_board(_many([foot().translate((x, y, -FLOOR)) for x, y in FEET]))
    return out


def _many(shapes: list[cq.Workplane]) -> cq.Workplane:
    first = shapes[0]
    for s in shapes[1:]:
        first = first.add(s)
    return first


def screw_up() -> cq.Workplane:
    """M3 x 6 that points up; z = 0 is the face the head presses on."""
    return rod(0, 0, 0, SCREW_L, SCREW_D).union(rod(0, 0, -SCREW_HEAD_H, 0, SCREW_HEAD_D))


def insert() -> cq.Workplane:
    """Drawn with the hole diameter: the knurl melts into the plastic."""
    return rod(0, 0, 0, INSERT_L - 1, INSERT_HOLE).cut(rod(0, 0, -1, INSERT_L + 1, SCREW_D))


def foot() -> cq.Workplane:
    return cq.Workplane("XY").rect(FOOT_W, FOOT_W).workplane(offset=-FOOT_H).rect(FOOT_W * 0.8, FOOT_W * 0.8).loft()


def speaker() -> cq.Workplane:
    """Visaton FRS 7 in the table frame, front down on the pad."""
    x, y, z = SPEAKER_X, SPEAKER_Y, SPEAKER_PAD
    h = SPEAKER_FRAME / 2
    s = box(x - h, y - h, z, x + h, y + h, z + SPEAKER_FLANGE).edges("|Z").fillet(5.0)
    s = s.cut(rod(x, y, z - 1, z + SPEAKER_CONE_RIM, SPEAKER_MAGNET_D))
    for a, b in speaker_screws():
        s = s.cut(rod(a, b, z - 1, z + 10, 4.5))
    basket = cq.Workplane("XY").circle(SPEAKER_BASKET_D / 2 - 1).workplane(offset=17.5).circle(24).loft().translate((x, y, z + SPEAKER_FLANGE - 0.01))
    return s.union(basket).union(rod(x, y, z + 20.5, z + SPEAKER_DEPTH, SPEAKER_MAGNET_D))


def plug_straight(length: float = 22.0) -> cq.Workplane:
    w, h = M["usb"]["plug_body"]
    y0 = H + M["usb"]["plug_gap"]
    s = box(USB_X - w / 2, y0, USB_Z - h / 2, USB_X + w / 2, y0 + length, USB_Z + h / 2).edges("|Y").fillet(3.0)
    return s.union(box(USB_X - 4.2, H - 5, USB_Z - 1.2, USB_X + 4.2, y0 + 1, USB_Z + 1.2))


def plug_angled() -> cq.Workplane:
    """Plug with the cable leaving towards the back of the board. Body size: an example, not from a data sheet.
    KNOWN FAULT of this version: such a body hits the wall of the bay 1.15 mm before the plug is fully in. See README.md, open points."""
    w, h = M["usb"]["plug_body"]
    y0 = H + M["usb"]["plug_gap"]
    s = box(USB_X - w / 2, y0, USB_Z + h / 2 - 17.0, USB_X + w / 2, y0 + 9.0, USB_Z + h / 2).edges("|Z").fillet(2.0)
    s = s.union(box(USB_X - 4.2, H - 5, USB_Z - 1.2, USB_X + 4.2, y0 + 1, USB_Z + 1.2))
    # the cable bends over the block with the tie
    y1, y2 = y0 + 6.0, H + BULKHEAD_GAP + BAY_WALL + TIE_TUNNEL[1] + TIE_BLOCK[2] + 2.05
    way = [(y1, USB_Z + h / 2 - 16.5), (y2, TIE_TOP_Z + 1.5), (y2, TIE_TOP_Z - 12), (y2 + 6, TIE_TOP_Z - 34)]
    cable = []
    for (ya, za), (yb, zb) in zip(way, way[1:]):
        d = cq.Vector(0, yb - ya, zb - za)
        cable.append(cq.Workplane(obj=cq.Solid.makeCylinder(2.0, d.Length, cq.Vector(USB_X, ya, za), d)))
    return _many([s, *cable])


# ====================================================================== output
def print_body(body: cq.Workplane) -> cq.Workplane:
    """Face down on the printer bed."""
    return body.rotate((0, 0, 0), (1, 0, 0), 180).translate((-W / 2, 0, FACE_Z))


def print_base(base: cq.Workplane) -> cq.Workplane:
    return base.translate((-W / 2, 0, FLOOR))


def write_window_dxf(path: Path) -> None:
    """Outline for the laser and the clear areas for the black print, in one file with two layers."""
    import ezdxf
    doc = ezdxf.new("R2010")
    doc.units = ezdxf.units.MM
    doc.layers.add("CUT", color=1)
    doc.layers.add("CLEAR_AREAS", color=5)
    ms = doc.modelspace()

    def rounded(b, r, layer):
        x0, x1, y0, y1 = b[0], b[2], up(b[3]), up(b[1])
        k = math.tan(math.pi / 8)
        p = [(x0 + r, y0, 0), (x1 - r, y0, k), (x1, y0 + r, 0), (x1, y1 - r, k), (x1 - r, y1, 0), (x0 + r, y1, k), (x0, y1 - r, 0), (x0, y0 + r, k)]
        ms.add_lwpolyline(p, format="xyb", close=True, dxfattribs={"layer": layer})

    rounded(window_size(), WINDOW_R - WINDOW_GAP, "CUT")
    rounded(clear_area(), 1.0, "CLEAR_AREAS")
    lx, ly = BOARD["power_led"]
    ms.add_circle((lx, up(ly)), 1.0, dxfattribs={"layer": "CLEAR_AREAS"})
    doc.header["$TDCREATE"] = doc.header["$TDUPDATE"] = 2461400.5       # the same file on every run
    doc.saveas(path)


def legend_size(legend: str) -> float:
    return {1: 8.0, 2: 4.6, 3: 3.9}.get(len(legend), 3.2)


def lettering(text: str, size: float, x: float, y: float, depth: float = 0.1) -> cq.Workplane:
    """Letters as thin solids, middle at x, y."""
    return cq.Workplane("XY").text(text, size, depth, font="DejaVu Sans", kind="bold", halign="center", valign="center").translate((x, y, 0))


def svg_path(letters: cq.Workplane) -> str:
    """The outlines of letters as one SVG path. SVG counts y down."""
    out = []
    for f in letters.faces("<Z").vals():
        for w in [f.outerWire(), *f.innerWires()]:
            runs = [[e.positionAt(i / n) for i in range(n + 1)] for e in w.Edges() for n in [1 if e.geomType() == "LINE" else 8]]
            pts = runs.pop(0)
            if runs and min((pts[0] - q).Length for r in runs for q in (r[0], r[-1])) < 1e-6 and min((pts[-1] - q).Length for r in runs for q in (r[0], r[-1])) > 1e-6:
                pts.reverse()
            while runs:
                i = min(range(len(runs)), key=lambda j: min((runs[j][0] - pts[-1]).Length, (runs[j][-1] - pts[-1]).Length))
                run = runs.pop(i)
                if (run[-1] - pts[-1]).Length < (run[0] - pts[-1]).Length:
                    run.reverse()
                pts += run[1:]
            out.append("M" + "L".join(f"{p.x:.2f} {-p.y:.2f}" for p in pts) + "Z")
    return "".join(out)


def write_artwork() -> None:
    """Print for the window (seen from the front: black, two clear areas, no lettering) and engraving of the 16 key tops, 1:1 in millimetres."""
    x0, y0, x1, y1 = window_size()
    c = clear_area()
    lx, ly = BOARD["power_led"]
    r = WINDOW_R - WINDOW_GAP
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{x1 - x0:.2f}mm" height="{y1 - y0:.2f}mm" viewBox="{x0:.2f} {y0:.2f} {x1 - x0:.2f} {y1 - y0:.2f}">\n'
           f'<rect id="black" x="{x0:.2f}" y="{y0:.2f}" width="{x1 - x0:.2f}" height="{y1 - y0:.2f}" rx="{r}" fill="#101214"/>\n'
           f'<rect id="clear-display" x="{c[0]:.2f}" y="{c[1]:.2f}" width="{c[2] - c[0]:.2f}" height="{c[3] - c[1]:.2f}" rx="1" fill="#bcd"/>\n'
           f'<circle id="clear-power-light" cx="{lx}" cy="{ly}" r="1" fill="#bcd"/>\n</svg>\n')
    (OUTPUT / "window-print.svg").write_text(svg, encoding="utf-8")
    e = JIG_POCKET / 2 + JIG_EDGE
    a, b = KEY_X[0] - e, KEY_Y[0] - e
    w, h = KEY_X[-1] - KEY_X[0] + 2 * e, KEY_Y[-1] - KEY_Y[0] + 2 * e
    marks = "".join(svg_path(lettering(t, legend_size(t), x, -y)) for t, (x, y) in zip(KEY_LEGENDS, KEYS))
    frame = "".join(f'<rect x="{x - 6}" y="{y - 6}" width="12" height="12" rx="0.5"/>' for x, y in KEYS)
    (OUTPUT / "key-tops.svg").write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w:.2f}mm" height="{h:.2f}mm" viewBox="{a:.2f} {b:.2f} {w:.2f} {h:.2f}">\n'
        f'<g id="guide-do-not-engrave" fill="none" stroke="#d33" stroke-width="0.1"><rect x="{a:.2f}" y="{b:.2f}" width="{w:.2f}" height="{h:.2f}" rx="3"/>{frame}</g>\n'
        f'<path id="engrave" d="{marks}" fill="#000" fill-rule="evenodd"/>\n</svg>\n', encoding="utf-8")


def main() -> None:
    OUTPUT.mkdir(exist_ok=True)
    parts = {"body": print_body(build_body()), "base": print_base(build_base()), "window": build_window().translate((0, 0, -FACE_Z + WINDOW_T)),
             "key-jig": build_jig()}
    for name, s in parts.items():
        n = s.solids().size()
        if n != 1:
            raise SystemExit(f"{name} is {n} pieces")
        cq.exporters.export(s, str(OUTPUT / f"{name}.step"))
        cq.exporters.export(s, str(OUTPUT / f"{name}.stl"), tolerance=0.03, angularTolerance=0.15)
        b = s.val().BoundingBox(0.01)
        print(f"{name}: {b.xlen:.1f} x {b.ylen:.1f} x {b.zlen:.1f} mm, {s.val().Volume() / 1000:.1f} cm3")
    write_window_dxf(OUTPUT / "window.dxf")
    write_artwork()


if __name__ == "__main__":
    main()
