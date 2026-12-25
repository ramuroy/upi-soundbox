#!/usr/bin/env python3
"""Writes ../output/mechanics.json: everything the case needs from the board, read from the built board and lay_data.py.

    python3 tools/lay_mechanics.py
"""

from __future__ import annotations

import json

import lay_data as D
from lay_check import Checker


def main() -> None:
    c = Checker(drc=False)
    j1, j2, u1 = c.at("J1"), c.at("J2"), c.at("U1")
    shapes = D.display(j2)
    ant = D.antenna(u1)
    a = D.ANT_FREE

    def r(v):
        return [r(x) for x in v] if isinstance(v, (list, tuple)) else round(v, 3)

    data = {
        "units": "mm",
        "origin": "upper left corner of the board, x to the right, y down, seen from the front",
        "z": "height over the front surface of the board, towards the user; the back of the board is at -board.thickness",
        "boxes": "x0, y0, x1, y1",
        "board": {"width": D.W, "height": D.H, "thickness": r(D.THICKNESS), "outline": r(D.OUTLINE), "corner_radius": D.CORNER,
                  "inner_corner_radius": D.CUT_R},
        "screws": {"hole": D.SCREW_D, "free_circle": D.SCREW_FREE, "at": {k: r(v) for k, v in D.SCREWS.items()}},
        "posts_behind_keypad": {"diameter": D.POST_D, "at": r(D.POSTS)},
        "keys": {"cap": D.KEY_CAP, "opening": D.KEY_CUT, "top_z": D.KEY_TOP, "top_z_tolerance": D.KEY_TOP_TOL,
                 "pins_z": -D.SW_PINS, "at": {f"SW{n}": r(c.at(f"SW{n}")) for n in range(1, 17)}},
        "display": {"panel": r(shapes["panel"]), "active_area": r(shapes["active"]), "tail": r(shapes["tail"]), "tail_wide_part": r(shapes["wide"]),
                    "back_z": r(D.DISP_BACK), "front_z": r(D.DISP_BACK + D.DISP_T), "tail_parts_height": D.TAIL_PARTS},
        "case_front": {"outer_z": D.FRONT_OUT, "outer_z_range": [D.KEY_TOP - D.KEY_OUT[1], D.KEY_TOP - D.KEY_OUT[0]], "inner_z": D.FRONT_IN, "gasket": D.GASKET},
        "usb": {"axis_x": r(j1[0]), "axis_z": D.J1_AXIS, "socket_face_y": r(j1[1] - D.J1_EDGE), "plug_body": [D.PLUG_W, D.PLUG_T], "plug_gap": D.PLUG_GAP},
        "antenna": {"box": r(ant), "no_metal": r((ant[0] - a, ant[1] - a, ant[2] + a, ant[3] + a)), "distance": a},
        "speaker": {"centre": r(D.SPK_AT), "frame": D.SPK_FRAME, "depth": D.SPK_DEPTH, "opening": D.SPK_CUT, "hole_circle": D.SPK_HOLES,
                    "magnet_z": r(-D.THICKNESS - D.SPK_GAP)},
        "speaker_connector": {"box": r(c.body("J3")), "side": "back", "height_with_plug": D.J3_MATED},
    }
    (D.OUTPUT / "mechanics.json").write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8")
    print("output/mechanics.json written")


if __name__ == "__main__":
    main()
