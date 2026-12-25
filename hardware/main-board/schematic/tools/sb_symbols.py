#!/usr/bin/env python3
"""Symbols of the main board (project library soundbox.kicad_sym).

IC and connector symbols are drawn here from the makers' pin tables; each comment names the file (in ../../datasheets/)
and PDF page. Resistors, capacitors, the coil, the LED, the speaker, the MOSFET, test points and power symbols are
copies of KiCad's own (KiCad libraries, CC-BY-SA 4.0 with the KiCad exception).
Helper functions adapted from an earlier board by the same owner.
"""

from __future__ import annotations

from sb_sch_lib import SYM_LIB, U, extract_symbol, fnum

I, O, B, P, PI, PO, N = "input", "output", "bidirectional", "passive", "power_in", "power_out", "no_connect"
Row = tuple[str, str, str]      # pin number, pin name, electrical type


def _pin(ptype: str, x: float, y: float, ang: int, name: str, num: str, length: float) -> str:
    return (f"\t\t(pin {ptype} line\n\t\t\t(at {fnum(x * U)} {fnum(y * U)} {ang})\n\t\t\t(length {fnum(length * U)})\n"
            f'\t\t\t(name "{name}"\n\t\t\t\t(effects (font (size 1.27 1.27)))\n\t\t\t)\n'
            f'\t\t\t(number "{num}"\n\t\t\t\t(effects (font (size 1.27 1.27)))\n\t\t\t)\n\t\t)\n')


def _wrap(name: str, prefix: str, desc: str, graphics: str, pins: str, name_offset: float = 0.508) -> str:
    def prop(k: str, v: str, hide: bool) -> str:
        return (f'\t(property "{k}" "{v}"\n\t\t(at 0 0 0)\n'
                f"\t\t(effects (font (size 1.27 1.27)){' (hide yes)' if hide else ''})\n\t)\n")
    return (f'(symbol "{SYM_LIB}:{name}"\n\t(pin_names (offset {name_offset}))\n\t(exclude_from_sim no)\n\t(in_bom yes)\n\t(on_board yes)\n'
            + prop("Reference", prefix, False) + prop("Value", name, False) + prop("Footprint", "", True)
            + prop("Datasheet", "", True) + prop("Description", desc, True)
            + f'\t(symbol "{name}_0_1"\n{graphics}\t)\n\t(symbol "{name}_1_1"\n{pins}\t)\n)')


def _rect(x1: float, y1: float, x2: float, y2: float) -> str:
    return (f"\t\t(rectangle\n\t\t\t(start {fnum(x1 * U)} {fnum(y1 * U)})\n\t\t\t(end {fnum(x2 * U)} {fnum(y2 * U)})\n"
            "\t\t\t(stroke (width 0.254) (type default))\n\t\t\t(fill (type background))\n\t\t)\n")


def _line(*pts: tuple[float, float]) -> str:
    xy = " ".join(f"(xy {fnum(x * U)} {fnum(y * U)})" for x, y in pts)
    return (f"\t\t(polyline\n\t\t\t(pts {xy})\n\t\t\t(stroke (width 0.254) (type default))\n\t\t\t(fill (type none))\n\t\t)\n")


def box(name: str, prefix: str, desc: str, half_w: int, left: list[Row | None], right: list[Row | None],
        top: list[tuple[int, Row]] = (), bottom: list[tuple[int, Row]] = (), length: int = 3) -> str:
    """Box symbol. Rows are 2 u apart, None leaves a gap. The box grows at the top or bottom for the names of pins there."""
    rows = max(len(left), len(right))
    half_h = rows + 1
    y_top = half_h + (4 if top else 0)
    y_bot = -half_h - (max(3, *(len(r[1]) for _, r in bottom)) if bottom else 0)
    pins = ""
    for side, lst in ((-1, left), (1, right)):
        for i, row in enumerate(lst):
            if row:
                pins += _pin(row[2], side * (half_w + length), half_h - 2 - 2 * i, 0 if side < 0 else 180, row[1], row[0], length)
    for x, row in top:
        pins += _pin(row[2], x, y_top + length, 270, row[1], row[0], length)
    for x, row in bottom:
        pins += _pin(row[2], x, y_bot - length, 90, row[1], row[0], length)
    return _wrap(name, prefix, desc, _rect(-half_w, y_top, half_w, y_bot), pins)


def _io(n: int, pin: int) -> Row:
    return (str(pin), f"IO{n}", B)


# U1. espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf, pin table p.11-13, grouped here by use.
ESP32 = box("ESP32-S3-WROOM-1-N16", "U", "Wi-Fi and Bluetooth module, 16 MB flash", 13,
            [("2", "3V3", PI), None, ("3", "EN", I), ("27", "IO0", B), ("37", "TXD0", B), ("36", "RXD0", B), None,
             _io(20, 14), _io(19, 13), None, _io(1, 39), _io(2, 38), None,
             _io(7, 7), _io(8, 12), _io(9, 17), _io(15, 8), None, _io(16, 9), _io(17, 10), _io(21, 23), _io(40, 33)],
            [_io(12, 20), _io(11, 19), _io(10, 18), _io(13, 21), _io(14, 22), _io(41, 34), _io(42, 35), None,
             _io(38, 31), None, _io(4, 4), _io(5, 5), _io(6, 6), _io(47, 24), None,
             _io(18, 11), _io(39, 32), _io(48, 25), _io(35, 28), _io(36, 29), _io(37, 30), _io(3, 15), _io(45, 26), _io(46, 16)],
            bottom=[(-4, ("1", "GND", PI)), (0, ("40", "GND", PI)), (4, ("41", "EPAD", PI))])

# U2. ti-TPS2597-SLVSGG5D.pdf p.4, Table 5-1, TPS25974x column. PG is an open drain that the design ties to ground, so it
# is typed passive (an open drain on ground is correct here and would otherwise be an ERC error).
TPS25974 = box("TPS25974LRPWR", "U", "eFuse, 28 V, circuit breaker, latch off", 8,
               [("5", "IN", PI), None, ("1", "EN/UVLO", I), None, ("2", "OVLO", I)],
               [("6", "OUT", PO), None, ("7", "DVDT", P), ("10", "ITIMER", P), ("9", "ILM", P)],
               bottom=[(-4, ("3", "PG", P)), (0, ("4", "PGTH", I)), (4, ("8", "GND", PI))])

# U3. ti-TPS629210-SLVSGE0B.pdf p.3, Table 6-1. PG typed passive for the same reason (p.14 allows ground).
TPS629210 = box("TPS629210DRLR", "U", "Buck converter, 1 A", 7,
                [("6", "VIN", PI), None, ("7", "EN", I), None, ("8", "MODE", I)],
                [("4", "SW", O), None, ("3", "VOS", I), None, ("1", "FB", I)],
                bottom=[(-2, ("2", "PG", P)), (2, ("5", "GND", PI))])

# U4. ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf p.4, Figure 6-1 (DBZ, pin 1 = GND) and p.3, Figure 5-1: no R or V after
# the threshold digits, so the standard pinout.
TLV809E = box("TLV809EA29DBZR", "U", "Reset supervisor, 2.93 V, 200 ms, push-pull, active low", 6,
              [("3", "VDD", PI)], [("2", "~{RESET}", O)], bottom=[(0, ("1", "GND", PI))])

# U5. adi-MAX98357A-MAX98357B-rev16.pdf p.15, pin table, TQFN column.
MAX98357A = box("MAX98357AETE+T", "U", "I2S class D amplifier", 8,
                [("16", "BCLK", I), ("14", "LRCLK", I), ("1", "DIN", I), None, ("4", "~{SD_MODE}", I), None, ("2", "GAIN_SLOT", I)],
                [("9", "OUTP", O), ("10", "OUTN", O), None, ("5", "N.C.", N), ("6", "N.C.", N), ("12", "N.C.", N), ("13", "N.C.", N)],
                top=[(-2, ("7", "VDD", PI)), (2, ("8", "VDD", PI))],
                bottom=[(-6, ("3", "GND", PI)), (-2, ("11", "GND", PI)), (2, ("15", "GND", PI)), (6, ("17", "EP", PI))])

# U6 to U8. ti-TPDxE05U06-SLVSBO7O.pdf p.4, Figure 4-3 and Table 4-2. Pins 6, 7, 9, 10 are "Not connected; used for
# optional straight-through routing", so they are typed passive and carry the net of the pad opposite.
TPD4E05U06 = box("TPD4E05U06DQAR", "U", "ESD protection, 4 lines", 6,
                 [("1", "D1+", P), None, ("2", "D1-", P), None, ("3", "GND", PI), None, ("4", "D2+", P), None, ("5", "D2-", P)],
                 [("10", "NC", P), None, ("9", "NC", P), None, ("8", "GND", PI), None, ("7", "NC", P), None, ("6", "NC", P)])

# J1. gct-USB4105-drawing-revB4.pdf p.1, signal table.
USB4105 = box("USB4105-GF-A", "J", "USB-C receptacle, USB 2.0, 16 contacts", 8, [],
              [("A4", "VBUS", P), ("A9", "VBUS", P), ("B4", "VBUS", P), ("B9", "VBUS", P), None,
               ("A5", "CC1", P), None, ("A7", "Dn1", P), ("B7", "Dn2", P), None, ("A6", "Dp1", P), ("B6", "Dp2", P), None,
               ("B5", "CC2", P), None, ("A8", "SBU1", P), ("B8", "SBU2", P), None,
               ("A1", "GND", P), ("A12", "GND", P), ("B1", "GND", P), ("B12", "GND", P), ("SH", "SHELL", P)])

# J2. Pin number = Molex circuit number (molex-54132-4062-SD-54132-064-revG.pdf p.1). Pin name = pin number and name
# printed for the panel (newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf p.5). Panel face up, tail straight: circuit = 41 - pin.
PANEL_NAMES = {1: "GND", 2: "NC", 3: "NC", 4: "NC", 5: "NC", 6: "SDO", 7: "VDD", 8: "VDDI", 9: "SDA", 10: "CSX", 11: "DCX",
               12: "WRX", 13: "RDX", **{14 + i: f"DB{i}" for i in range(16)}, 30: "/RES", 31: "IM0", 32: "IM1", 33: "IM2",
               34: "LED-K1", 35: "LED-K2", 36: "LED-K3", 37: "LED-K4", 38: "LED-A", 39: "GND", 40: "TE"}
J2_FPC = box("54132-4062", "J", "FPC connector, 40 circuits, 0.5 mm, bottom contact", 8,
             [(str(41 - pin), f"P{pin}_{PANEL_NAMES[pin]}", P) for pin in range(1, 41)], [],
             bottom=[(0, ("MP", "NAILS", P))])

# SW1 to SW16. aratas-omron-B3W-A075-E1-08.pdf p.5, B3W-4150: 1-2 joined, 3-4 joined, contact between them, 5 = frame.
B3W = _wrap("B3W-4150", "SW", "Tactile switch, 12 x 12 mm, with ground terminal",
            _rect(-3, 3, 3, -3) + _line((-3, 1), (-2, 1), (-2, -1), (-3, -1)) + _line((3, 1), (2, 1), (2, -1), (3, -1))
            + _line((-2, 0), (-1, 0), (1, 1)) + _line((2, 0), (1, 0)) + _line((0, -3), (0, -2)) + _line((-1, -2), (1, -2)),
            _pin(P, -5, 1, 0, "~", "1", 2) + _pin(P, -5, -1, 0, "~", "2", 2) + _pin(P, 5, 1, 180, "~", "3", 2)
            + _pin(P, 5, -1, 180, "~", "4", 2) + _pin(P, 0, -5, 90, "~", "5", 2))

# Parts that are bought with the board but have no footprint on it.
OFF_BOARD = _wrap("OffBoardPart", "DS", "Bought part without a footprint", _rect(-14, 3, 14, -3), "")


def _power(stock: str, name: str) -> str:
    return extract_symbol("power", stock, name).replace(f'"{stock}"', f'"{name}"').replace(f'\\"{stock}\\"', f'\\"{name}\\"')


def all_symbols() -> dict[str, str]:
    return {
        "ESP32-S3-WROOM-1-N16": ESP32, "TPS25974LRPWR": TPS25974, "TPS629210DRLR": TPS629210, "TLV809EA29DBZR": TLV809E,
        "MAX98357AETE+T": MAX98357A, "TPD4E05U06DQAR": TPD4E05U06, "USB4105-GF-A": USB4105, "54132-4062": J2_FPC,
        "B3W-4150": B3W, "OffBoardPart": OFF_BOARD,
        "AO3400A": extract_symbol("Transistor_FET", "Q_NMOS_GSD", "AO3400A").replace('"Q_NMOS_GSD"', '"AO3400A"'),
        "R": extract_symbol("Device", "R"), "C": extract_symbol("Device", "C"), "L": extract_symbol("Device", "L"),
        "LED": extract_symbol("Device", "LED"), "Speaker": extract_symbol("Device", "Speaker"),
        "Conn_01x02": extract_symbol("Connector_Generic", "Conn_01x02").replace("Connector*:*_1x??_*", "JST_XH*"), "TestPoint": extract_symbol("Connector", "TestPoint"),
        "GND": _power("GND", "GND"), "VBUS": _power("VBUS", "VBUS"), "3V3": _power("+3V3", "3V3"), "5V0": _power("+5V", "5V0"),
        "PWR_FLAG": _power("PWR_FLAG", "PWR_FLAG"),
    }
