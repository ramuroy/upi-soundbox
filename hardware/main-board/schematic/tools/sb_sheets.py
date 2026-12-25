#!/usr/bin/env python3
"""The six sheets of the main board schematic. Source of truth: ../../design/architecture.md and parts.md.

Net names are the record's. Where the record uses one name for both sides of a series resistor, the side away from the
module gets its own name here (list: SIDE_NAMES in sb_check.py).
Positions are in u (1.27 mm). See sb_sch_lib.py.
"""

from __future__ import annotations

from sb_parts import KEY_TOP, KEY_TOP_DEFAULT, KEYS, KINDS
from sb_sch_lib import Placed, Sheet

DS = "${KIPRJMOD}/../../datasheets/"

SHEETS = [
    ("power-input", "Power input: USB-C and eFuse"),
    ("buck-reset", "3.3 V supply and reset"),
    ("module", "ESP32-S3 module"),
    ("display", "Display and backlight"),
    ("audio", "Audio"),
    ("keypad", "Keypad"),
]


# ------------------------------------------------------------------------------------------------ helpers
def part(s: Sheet, ref: str, kind: str, x: float, y: float, rot: int = 0, why: str = "", **kw) -> Placed:
    k = KINDS[kind]
    fields = {"MPN": k.mpn, "Manufacturer": k.maker, "Datasheet file": k.datasheet}
    if k.note:
        fields["Bought with it"] = k.note
    fields.update(kw.pop("fields", {}))
    return s.sym(ref, k.symbol, x, y, rot=rot, value=k.value, footprint=k.footprint, fields=fields, datasheet=DS + k.datasheet,
                 description=why or k.value, on_board=bool(k.footprint), **kw)


def h(s: Sheet, ref: str, kind: str, x: float, y: float, why: str) -> Placed:
    """Two-pin part drawn flat: pin 1 left at x-3, pin 2 right at x+3."""
    return part(s, ref, kind, x, y, rot=90, why=why, ref_at=(0, -3.3, "c"), val_at=(0, -1.8, "c"))


def v(s: Sheet, ref: str, kind: str, x: float, y: float, why: str, dx: float = 1.7) -> Placed:
    """Two-pin part drawn upright: pin 1 at y-3, pin 2 at y+3."""
    return part(s, ref, kind, x, y, why=why, ref_at=(dx, -0.9, "l"), val_at=(dx, 0.8, "l"))


def tp(s: Sheet, num: int, net: str, x: float, y: float, dia: float = 1.0, kind: str = "l", name: str = "", what: str = "") -> None:
    """Test pad with its net label under it. kind: l = local net, g = net on other sheets too, p = power net."""
    s.sym(f"TP{num}", "TestPoint", x, y, value=name or net, footprint=f"TestPoint_Pad_D{dia:.1f}mm", in_bom=False,
          ref_at=(0, -4.3, "c"), val_at=(0, 0, "c"), hide_value=True, description=what or f"test pad {name or net}")
    s.w((x, y), (x, y + 2))
    if kind == "p":
        s.pwr(net, x, y + 2, down=True)
    elif kind == "g":
        s.glab(net, x, y + 2, "d")
    else:
        s.lab(net, x, y + 2, "d")


# ------------------------------------------------------------------------------------------------ 1 power input
def power_input(s: Sheet) -> None:
    s.box(10, 12, 74, 124, "USB-C receptacle")
    j1 = part(s, "J1", "J1", 26, 92, ref_at=(0, -26.5, "c"), val_at=(0, -25, "c"), why="USB-C receptacle; both plug sides work")
    vb = 30                                                        # height of the VBUS line
    for p in ("A4", "A9", "B4", "B9"):
        s.w(j1.p(p), (40, j1.p(p)[1]))
    s.w((40, j1.p("B9")[1]), (40, vb))
    for p in ("A1", "A12", "B1", "B12", "SH"):
        s.w(j1.p(p), (40, j1.p(p)[1]))
    s.w((40, j1.p("A1")[1]), (40, 117))
    s.gnd(40, 117)
    s.w((40, 116), (47, 116))
    s.flag(47, 116)
    s.nc(j1.p("A8"), j1.p("B8"))
    for a, b in (("A7", "B7"), ("A6", "B6")):
        s.w(j1.p(a), (39, j1.p(a)[1]), (39, j1.p(b)[1]), j1.p(b))

    # ---- VBUS line, damping, eFuse
    s.box(76, 12, 320, 62, "eFuse: off above 5.59 to 5.88 V; breaker at 1.55 to 1.905 A, stays off until unplugged")
    s.w((40, vb), (172, vb))
    s.pwr("VBUS", 52, vb)
    s.flag(60, vb)
    r101 = v(s, "R101", "2R7", 80, 35, "input damping, half")
    r102 = v(s, "R102", "2R7", 100, 35, "input damping, half")
    for r in (r101, r102):
        s.w((r.x, vb), r.p(1))
    s.w(r101.p(2), (80, 41), (100, 41), r102.p(2))
    s.lab("VBUS_DAMP", 81, 41)
    c1 = v(s, "C1", "C4u7", 92, 46, "input capacitor behind the damping resistors")
    s.w((92, 41), c1.p(1))
    s.gnd(*c1.p(2))
    c11 = v(s, "C11", "C100n", 120, 35, "at U2 IN and GND, smallest loop (TI p.42)")
    s.w((120, vb), c11.p(1))
    s.gnd(*c11.p(2))

    r4 = v(s, "R4", "499k", 138, 35, "EN divider top; TI asks at least 350 k above 5 V (p.6 note 2)")
    r5 = v(s, "R5", "200k", 138, 51, "EN divider bottom")
    s.w((138, vb), r4.p(1))
    s.w(r4.p(2), r5.p(1))
    s.gnd(*r5.p(2))
    c17 = v(s, "C17", "C10n", 122, 51, "at U2 pin 1: keeps plug-in ringing off EN")
    s.w((138, 40), (122, 40), c17.p(1))
    s.gnd(*c17.p(2))
    r11 = v(s, "R11", "43.2k", 153, 35, "over-voltage divider top")
    r12 = v(s, "R12", "11.5k", 153, 51, "over-voltage divider bottom")
    s.w((153, vb), r11.p(1))
    s.w(r11.p(2), r12.p(1))
    s.gnd(*r12.p(2))
    c13 = v(s, "C13", "C4n7", 169, 51, "stops plug-in ringing from locking out a good charger")
    s.gnd(*c13.p(2))
    u2 = part(s, "U2", "U2", 200, 34, ref_at=(-8, -8.6, "l"), val_at=(-8, -7.1, "l"), why="eFuse")
    s.w((172, vb), u2.p(5))
    s.w((138, 40), (180, 40), (180, 34), u2.p(1))
    s.lab("EFUSE_EN", 139, 40)
    s.w((153, 45), (184, 45), (184, 38), u2.p(2))
    s.w((169, 45), c13.p(1))
    s.lab("EFUSE_OVLO", 154, 45)
    for p in ("3", "4", "8"):
        s.w(u2.p(p), (u2.p(p)[0], 49))
    s.w((196, 49), (204, 49))
    s.gnd(200, 49)
    # right side: pins 9, 10, 7
    r3 = v(s, "R3", "3.32k", 226, 51, "current limit; a value TI tests (p.7)")
    c14 = v(s, "C14", "C10n", 242, 51, "blanking: overloads under 4.0 ms pass")
    c12 = v(s, "C12", "C4n7", 260, 51, "output ramp: 5 V in 4 to 19 ms")
    s.w(u2.p(9), (226, u2.p(9)[1]), r3.p(1))
    s.w(u2.p(10), (242, u2.p(10)[1]), c14.p(1))
    s.w(u2.p(7), (260, u2.p(7)[1]), c12.p(1))
    s.lab("EFUSE_ILM", 213, u2.p(9)[1])
    s.lab("EFUSE_ITIMER", 228, u2.p(10)[1])
    s.lab("EFUSE_DVDT", 245, u2.p(7)[1])
    for c in (r3, c14, c12):
        s.gnd(*c.p(2))
    s.w(u2.p(6), (272, vb))
    s.pwr("5V0", 272, vb)
    s.text("5V0 feeds U3 (page 3), the backlight\n(page 5) and the amplifier (page 6)", 278, 28.5, 1.5)

    # ---- CC and USB data
    s.box(76, 64, 320, 124, "ESD array, source current sense, USB data")
    u6 = part(s, "U6", "ESD", 96, 88, ref_at=(-6, -12.6, "l"), val_at=(-6, -11.1, "l"), why="ESD protection at J1")
    s.w(j1.p("A5"), u6.p(1))
    s.w((39, j1.p("A7")[1]), u6.p(2))
    s.w((39, j1.p("B6")[1]), u6.p(4))
    s.w(j1.p("B5"), u6.p(5))
    y1, y2, y4, y5 = (u6.p(n)[1] for n in (1, 2, 4, 5))            # 80, 84, 92, 96
    for net, y in (("CC1", y1), ("USB_DN_J1", y2), ("USB_DP_J1", y4), ("CC2", y5)):
        s.lab(net, 60, y)
    s.gnd(u6.p(3)[0], u6.p(3)[1], left=True)
    s.w(u6.p(8), (107, 88))
    s.gnd(107, 88)
    for up, y0, ya, rd, rs, rb, cb, net, sense in ((True, y1, 72, "R1", "R15", "R17", "C15", "CC1", "CC1_SENSE"),
                                                   (False, y5, 104, "R2", "R16", "R18", "C16", "CC2", "CC2_SENSE")):
        ser = h(s, rs, "100k", 144, ya, "CC sense divider, near J1")
        s.w(u6.p(10 if up else 6), (112, y0), (112, ya), ser.p(1))
        s.lab(net, 113, ya)
        s.w(ser.p(2), (190, ya))
        s.glab(sense, 190, ya, "r", "output")
        for ref, kind, x, why in ((rd, "5.1k", 122, "Rd: tells the source that a sink is present"),
                                  (rb, "100k", 154, "CC sense divider: pin at most 1.04 V with any source"), (cb, "C100n", 172, "at the module pin")):
            q = v(s, ref, kind, x, ya + 4, why)
            s.w((x, ya), q.p(1))
            s.gnd(*q.p(2))
    for y, pin, net, ref, out in ((y2, 9, "USB_DN_J1", "R20", "USB_DN"), (y4, 7, "USB_DP_J1", "R19", "USB_DP")):
        q = h(s, ref, "22R", 210, y, "series, as Espressif asks (HDG p.22)")
        s.w(u6.p(pin), q.p(1))
        s.lab(net, 132, y)
        s.w(q.p(2), (222, y))
        s.glab(out, 222, y, "r", "bidirectional")
    s.text("J1 A5 = CC1, B5 = CC2.\nA6 and B6 are both D+, A7 and B7 both D-:\neither plug side works.\n\nU6 pads 6, 7, 9, 10 have no chip connection\n"
           "(TI p.4). The track runs straight through the\npart, so each carries the net of the pad\nopposite: 1-10, 2-9, 4-7, 5-6.", 246, 72, 1.6)

    # ---- test pads and notes
    s.box(10, 126, 320, 146, "Test pads")
    for i, (n, net, dia, kind, name) in enumerate((
            (1, "VBUS", 1.5, "p", ""), (2, "5V0", 1.5, "p", ""), (4, "GND", 1.5, "p", "GND at J1"), (14, "CC1", 1.0, "l", ""), (15, "CC2", 1.0, "l", ""),
            (16, "CC1_SENSE", 1.0, "g", ""), (17, "CC2_SENSE", 1.0, "g", ""), (12, "USB_DP", 1.0, "g", ""), (13, "USB_DN", 1.0, "g", ""),
            (18, "EFUSE_EN", 1.0, "l", ""), (19, "EFUSE_OVLO", 1.0, "l", ""))):
        tp(s, n, net, 40 + 24 * i, 134, dia, kind, name)
    s.box(10, 148, 320, 196, "Why it is built this way")
    s.text(
        "1. VBUS enters through all four VBUS contacts: 5 A together (gct-USB4105-spec-revA3 p.2), 1.98 A at worst here.\n"
        "2. R101, R102, C1: the cable would ring with a bare ceramic capacitor. With 1.35 ohm in series a live 21 V plug-in peaks at 26.9 V on a 4 µH cable; U2 stands 28 V\n"
        "    (ti-TPS2597 p.5, budget section 2). C11 sits alone on VBUS because TI wants at least 0.1 µF right at the IN pin (p.42).\n"
        "3. EN and OVLO have separate dividers. TI asks for at least 350 k above EN on supplies over 5 V (p.6 note 2); at that impedance the pin leakage would\n"
        "    spoil the over-voltage threshold, so OVLO has its own 0.1 % low-ohmic divider.\n"
        "4. C13: ringing lifts OVLO above its threshold for some microseconds; 4.7 nF hides that. More would act too late: 5V0 must stay under 6 V. C17 does the\n"
        "    same for EN, which would reach 8.1 V without it; its absolute maximum is 6.5 V (p.5).\n"
        "5. R3 = 3.32 k is a value TI tests: 1.55 to 1.905 A (p.7). Keep the ILM track under 50 pF (p.30, p.42). No test pad here.\n"
        "6. C14: overloads shorter than 4.0 ms pass (speaker, Wi-Fi), at 12.8 ms at the latest the breaker opens and stays open until the cable is out for 5 s (p.30-31).\n"
        "7. PG (open drain) and PGTH (input, not left floating) are not used: both to ground, inside their ratings (p.4, p.5).\n"
        "8. CC sense: GPIO1 and GPIO2 see half of the CC voltage, at most 1.04 V, under Espressif's 1.4 V start-up rule (budget section 7).",
        12, 153, 1.6)
    s.text("Layout: C11 at U2 pin 5 and pin 8. R3, C12, C13, C14, C17 and both dividers next to U2, away from the buck. U3 and C2 directly beside U2 pin 6.\n"
           "R101, R102, C1 and U6 beside J1. C15, C16 at the module pins, R15, R16 near J1. D+ and D- as a 90 ohm pair.", 12, 183, 1.6, bold=True)


# ------------------------------------------------------------------------------------------------ 2 buck and reset
def buck_reset(s: Sheet) -> None:
    s.box(20, 16, 310, 78, "3.3 V buck converter, 2.5 MHz, forced PWM")
    u3 = part(s, "U3", "U3", 120, 48, ref_at=(-7, -8.6, "l"), val_at=(-7, -7.1, "l"), why="buck converter")
    yv = u3.p(6)[1]                                                 # 44
    s.w((60, yv), u3.p(6))
    s.pwr("5V0", 60, yv)
    c2 = v(s, "C2", "C10u", 76, 52, "input capacitor at U3 pin 6 and pin 5")
    s.w((76, yv), c2.p(1))
    s.gnd(*c2.p(2))
    s.w(u3.p(7), (106, u3.p(7)[1]))
    s.w(u3.p(8), (106, u3.p(8)[1]), (106, yv))
    s.w(u3.p(2), (118, 62), (122, 62), u3.p(5))
    s.gnd(120, 62)
    l1 = h(s, "L1", "L1", 150, yv, "output coil")
    s.w(u3.p(4), l1.p(1))
    s.lab("BUCK_SW", 133, yv)
    s.w(l1.p(2), (236, yv))
    c3 = v(s, "C3", "C22u", 170, 52, "output capacitor; VOS is sensed at its pad")
    s.w((170, yv), c3.p(1))
    s.gnd(*c3.p(2))
    s.w(u3.p(3), (170, u3.p(3)[1]))
    r13 = v(s, "R13", "43.2k", 196, 53, "feedback top")
    r14 = v(s, "R14", "10.0k", 196, 67, "feedback bottom")
    s.w((196, yv), r13.p(1))
    s.w(r13.p(2), r14.p(1))
    s.w(u3.p(1), (138, u3.p(1)[1]), (138, 62), (196, 62))
    s.lab("BUCK_FB", 140, 62)
    s.gnd(*r14.p(2))
    s.flag(224, yv)
    s.pwr("3V3", 236, yv)
    s.text("3V3: 3.192 V nominal, 3.135 to 3.239 V at DC.\nC4 22 µF and C6 0.1 µF belong to this rail\nand stand at the module (page 4).", 242, 42, 1.6)

    s.box(20, 82, 200, 126, "Reset")
    u4 = part(s, "U4", "U4", 90, 100, ref_at=(-6, -4.6, "l"), val_at=(-6, -3.1, "l"), why="holds the module in reset until 3V3 is good")
    s.w((60, 100), u4.p(3))
    s.pwr("3V3", 60, 100)
    c10 = v(s, "C10", "C100n", 68, 106, "at U4 pin 3")
    s.w((68, 100), c10.p(1))
    s.gnd(*c10.p(2))
    s.gnd(*u4.p(1))
    r39 = h(s, "R39", "1.02k", 126, 100, "lets a fixture pull CHIP_PU low against U4")
    s.w(u4.p(2), r39.p(1))
    s.lab("SUPERVISOR_RESET", 100, 100)
    s.w(r39.p(2), (140, 100))
    s.glab("CHIP_PU", 140, 100, "r", "output")
    s.text("No capacitor on CHIP_PU: U4 holds it low for 130 to 270 ms (p.9),\nthe module needs 50 µs.", 104, 108, 1.6)

    s.box(206, 82, 310, 126, "Power light")
    r9 = v(s, "R9", "1.02k", 240, 96, "LED current 0.6 to 1.5 mA")
    s.pwr("3V3", 240, 91)
    s.w((240, 91), r9.p(1))
    d1 = part(s, "D1", "D1", 240, 106, rot=90, why="power light; pin 1 is the cathode (Kingbright p.1)", ref_at=(3, -0.9, "l"), val_at=(3, 0.8, "l"))
    s.w(r9.p(2), d1.p(2))
    s.lab("PWR_LED_A", 240, 101)
    s.gnd(*d1.p(1))

    s.box(20, 130, 310, 190, "Why it is built this way")
    s.text(
        "1. The output window is narrow: 3.034 V is the highest voltage at which U4 lets the module start, 3.300 V is the limit for eFuse writes and for the panel's IOVDD.\n"
        "    0.1 % feedback resistors keep 3V3 between 3.135 and 3.239 V (budget section 3).\n"
        "2. EN and MODE are tied to the input at C2. MODE high = external feedback, 2.5 MHz, forced PWM, output discharge (ti-TPS629210 Table 8-1).\n"
        "3. PG is not used; TI allows ground or open (p.14).\n"
        "4. R39: a fixture may pull CHIP_PU low. U4 then drives 3.3 mA, its limit is 5 mA (ti-TLV803E p.6).\n"
        "5. U4 has the standard DBZ pinout: 1 = GND, 2 = RESET, 3 = VDD (p.3 figure 5-1, p.4 figure 6-1). Parts with R or V in the number are wired differently.",
        22, 135, 1.6)
    s.text("Layout: C2 against U3 pins 6 and 5. C3 ground at U3 ground. R13, R14 at pin 1. VOS and FB away from BUCK_SW and L1 (p.40).\n"
           "No copper and no holes under L1 except its pads (Murata p.7). No test pad on BUCK_SW.", 22, 164, 1.6, bold=True)


# ------------------------------------------------------------------------------------------------ 3 module
def module(s: Sheet) -> None:
    u1 = part(s, "U1", "U1", 160, 78, ref_at=(-13, -28.6, "l"), val_at=(-13, -27.1, "l"), why="Wi-Fi module")
    lx, rx = 126, 194
    y3 = u1.p(2)[1]
    s.w((60, y3), u1.p(2))
    s.pwr("3V3", 60, y3)
    c4 = v(s, "C4", "C22u", 74, y3 + 6, "at module pin 2")
    c6 = v(s, "C6", "C100n", 94, y3 + 6, "at module pin 2")
    for c in (c4, c6):
        s.w((c.x, y3), c.p(1))
        s.gnd(*c.p(2))
    left = {3: ("CHIP_PU", "input"), 14: ("USB_DP", "bidirectional"), 13: ("USB_DN", "bidirectional"),
            39: ("CC1_SENSE", "input"), 38: ("CC2_SENSE", "input"),
            7: ("KEY_ROW0", "output"), 12: ("KEY_ROW1", "output"), 17: ("KEY_ROW2", "output"), 8: ("KEY_ROW3", "output"),
            9: ("KEY_COL0", "input"), 10: ("KEY_COL1", "input"), 23: ("KEY_COL2", "input"), 33: ("KEY_COL3", "input")}
    right = {20: ("LCD_SCLK", "output"), 19: ("LCD_MOSI", "output"), 18: ("LCD_CS", "output"), 21: ("LCD_DC", "output"),
             22: ("LCD_RES", "output"), 34: ("LCD_SDO", "input"), 35: ("LCD_TE", "input"), 31: ("BL_PWM", "output"),
             4: ("I2S_BCLK", "output"), 5: ("I2S_LRCLK", "output"), 6: ("I2S_DOUT", "output"), 24: ("AMP_SD", "output")}
    for p, (net, shape) in left.items():
        s.w(u1.p(p), (lx, u1.p(p)[1]))
        s.glab(net, lx, u1.p(p)[1], "l", shape)
    for p, (net, shape) in right.items():
        s.w(u1.p(p), (rx, u1.p(p)[1]))
        s.glab(net, rx, u1.p(p)[1], "r", shape)
    for p, net in ((27, "BOOT"), (37, "U0TXD"), (36, "U0RXD")):
        s.w(u1.p(p), (lx, u1.p(p)[1]))
        s.lab(net, lx, u1.p(p)[1])
    s.nc(*(u1.p(p) for p in (11, 32, 25, 28, 29, 30, 15, 26, 16)))
    for p in (1, 40, 41):
        s.w(u1.p(p), (u1.p(p)[0], 114))
    s.w((156, 114), (164, 114))
    s.gnd(160, 114)

    for y, t in ((57, "display, SPI at up to 40 MHz; R21 stands at pin 20"), (73, "backlight PWM"), (79, "I2S and amplifier enable"),
                 (87, "GPIO18, 39, 48: spare. GPIO39 has a pull-up in reset (chip datasheet p.17)"), (93, "GPIO35, 36, 37: kept free, lost with an octal-PSRAM module"),
                 (99, "GPIO3, 45, 46: straps. No track, no pad.\nNever burn EFUSE_STRAP_JTAG_SEL.")):
        s.text(t, 212, y - 2.8, 1.6)

    s.box(20, 122, 206, 152, "Fixture row: six 1.5 mm pads in one line, 2.54 mm apart, in this order")
    for i, (n, net, kind, name) in enumerate(((3, "3V3", "p", ""), (5, "GND", "p", "GND at U1"), (8, "CHIP_PU", "g", ""), (9, "BOOT", "l", ""),
                                              (10, "U0TXD", "l", ""), (11, "U0RXD", "l", ""))):
        tp(s, n, net, 34 + 18 * i, 132, 1.5, kind, name)
    s.text("CHIP_PU may be pulled low,\nnever driven high.\nBOOT low at power-up\n= download mode.\nU0TXD, U0RXD: the route\nthat always flashes.", 142, 127, 1.6)
    s.box(210, 122, 310, 152, "Boot strap")
    r34 = v(s, "R34", "5.1k", 250, 134, "GPIO0 high at start = normal boot")
    s.pwr("3V3", 250, 129)
    s.w((250, 129), r34.p(1))
    s.w(r34.p(2), (250, 142), (254, 142))
    s.lab("BOOT", 254, 142)

    s.box(20, 156, 310, 196, "Why it is built this way")
    s.text(
        "1. Module pins and names: espressif-ESP32-S3-WROOM-1 v1.8 p.11-13. Pin 41 (EPAD) is soldered, with vias.\n"
        "2. BOOT has a pull-up and no capacitor: a capacitor there can start the chip in download mode (Espressif hardware guide p.18).\n"
        "3. GPIO4 to 18 pull low for about 60 µs at power-up. Everything on them tolerates that: the amplifier is off, the panel reset is a valid reset, a keypad row pulse looks like a scan.\n"
        "4. In USB download mode the ROM drives GPIO38 and 39 low and GPIO40 high. All harmless here.",
        22, 161, 1.6)
    s.text("Layout: C4 and C6 at pin 2. Short CHIP_PU track. Antenna end over the board edge, 15 mm clear on all sides (hardware guide p.33).\n"
           "U0TXD and U0RXD pads beside the module.", 22, 178, 1.6, bold=True)


# ------------------------------------------------------------------------------------------------ 4 display
def display(s: Sheet) -> None:
    j2 = part(s, "J2", "J2", 262, 66, ref_at=(-8, -44.6, "l"), val_at=(-8, -43.1, "l"), why="display connector; pin number = Molex circuit number")
    x0 = j2.p(1)[0]                                                 # 252
    y = {pin: j2.p(41 - pin)[1] for pin in range(1, 41)}            # by panel pin

    def grounds(*pins: int) -> None:
        for p in pins:
            s.w((x0, y[p]), (x0 - 3, y[p]))
            s.gnd(x0 - 3, y[p], left=True)
    grounds(1, 13, 31, 39)
    s.nc(*((x0, y[p]) for p in (2, 3, 4, 5)))
    for p in range(14, 30):
        s.w((x0, y[p]), (x0 - 3, y[p]))
    s.w((x0 - 3, y[14]), (x0 - 3, y[29]))
    s.w((x0 - 3, y[21]), (x0 - 5, y[21]))
    s.gnd(x0 - 5, y[21], left=True)
    s.w((x0, y[7]), (x0 - 3, y[7]))
    s.w((x0, y[8]), (x0 - 3, y[8]), (x0 - 3, y[7]))
    s.pwr("3V3", x0 - 3, y[7], left=True)
    # bus
    s.w((x0, y[6]), (212, y[6]))
    s.glab("LCD_SDO", 212, y[6], "l", "output")
    s.w((x0, y[9]), (212, y[9]))
    s.glab("LCD_MOSI", 212, y[9], "l", "input")
    s.w((x0, y[10]), (188, y[10]))
    s.glab("LCD_CS", 188, y[10], "l", "input")
    r35 = v(s, "R35", "5.1k", 194, y[10] - 6, "panel ignores the bus while the module resets")
    s.w(r35.p(2), (194, y[10]))
    s.pwr("3V3", *r35.p(1))
    r21 = part(s, "R21", "22R", 184, y[11], rot=90, why="clock series resistor, at the module", ref_at=(-3, 1.8, "l"), val_at=(1, 1.8, "l"))
    s.w((x0, y[11]), r21.p(2))
    s.lab("LCD_SCLK_J2", 216, y[11])
    s.w(r21.p(1), (176, y[11]))
    s.glab("LCD_SCLK", 176, y[11], "l", "input")
    s.w((x0, y[12]), (212, y[12]))
    s.glab("LCD_DC", 212, y[12], "l", "input")
    s.w((x0, y[30]), (212, y[30]))
    s.glab("LCD_RES", 212, y[30], "l", "input")
    s.w((x0, y[33]), (x0 - 3, y[33]), (x0 - 3, y[32]))
    r37 = part(s, "R37", "1.02k", 224, y[32], rot=90, ref_at=(-3, 1.8, "l"), val_at=(1, 1.8, "l"),
               why="IM1, IM2 high = 4-wire SPI; limits the short if an old Rev1A panel is fitted")
    s.w((x0, y[32]), r37.p(2))
    s.lab("LCD_IM1_IM2", 229, y[32])
    s.pwr("3V3", r37.p(1)[0], y[32], left=True)
    s.w((x0, y[40]), (x0 - 3, y[40]))
    s.glab("LCD_TE", x0 - 3, y[40], "l", "output")
    s.w((x0, y[38]), (x0 - 3, y[38]))
    s.pwr("5V0", x0 - 3, y[38], left=True)
    s.gnd(262, j2.p("MP")[1])

    # backlight
    col = {34: 156, 35: 178, 36: 200, 37: 222}
    yr = 118
    for i, (p, x) in enumerate(col.items()):
        r = v(s, f"R6{i + 1}", "130R", x, yr, f"backlight ballast for LED-K{i + 1}; record name R6{'abcd'[i]}")
        s.w((x0, y[p]), (x, y[p]), r.p(1))
        s.lab(f"LED_K{i + 1}", 238, y[p])
        s.w(r.p(2), (x, yr + 6))
    s.w((156, yr + 6), (222, yr + 6))
    s.lab("BL_DRAIN", 206, yr + 6)
    q1 = part(s, "Q1", "Q1", 202, 133, ref_at=(4.5, -0.9, "l"), val_at=(4.5, 0.8, "l"), why="backlight switch")
    s.w((204, yr + 6), q1.p(3))
    s.gnd(*q1.p(2))
    r38 = h(s, "R38", "1.02k", 168, 133, "gate series resistor")
    s.w(r38.p(2), q1.p(1))
    s.lab("BL_GATE", 174, 133)
    r7 = v(s, "R7", "100k", 184, 139, "backlight off while the module is in reset")
    s.w((184, 133), r7.p(1))
    s.gnd(*r7.p(2))
    s.w((160, 133), r38.p(1))
    s.glab("BL_PWM", 160, 133, "l", "input")

    # decoupling
    s.box(16, 14, 140, 42, "Panel supply")
    s.w((36, 24), (76, 24))
    s.pwr("3V3", 36, 24)
    c7 = v(s, "C7", "C100n", 48, 30, "at J2 circuit 34 (VDD)")
    c8 = v(s, "C8", "C100n", 76, 30, "at J2 circuit 33 (VDDI)")
    for c in (c7, c8):
        s.w((c.x, 24), c.p(1))
        s.gnd(*c.p(2))
    s.text("C7 at circuit 34 (VDD),\nC8 at circuit 33 (VDDI).", 98, 24, 1.6)

    part(s, "DS1", "DS1", 300, 40, ref_at=(0, -1.2, "c"), val_at=(0, 1, "c"), fields={"Bought with it": "Rev1B only"},
         why="2.8 inch panel, part revision Rev1B only; plugs into J2")
    s.text("Pin number at J2 = connector circuit.\nP number = pin printed for the panel.\n\nPanel face up, tail straight into J2:\n  circuit = 41 - panel pin\nAny fold in the tail changes this.\nDrawing to scale:\n  drawings/display-connector.pdf\n\nAccept only panels whose label\nends in _Rev1B.", 280, 48, 1.6)

    s.box(16, 46, 140, 106, "Why it is built this way")
    s.text(
        "1. In SPI mode the panel pin called DCX is the clock and the pin\n    called WRX is data/command (newhaven p.5). The nets carry\n    the names of what they do.\n"
        "2. IM0 low, IM1 and IM2 high = 4-wire SPI (p.5). High goes to 3V3,\n    never to LED-A, which is 5 V.\n"
        "3. RDX and DB0 to DB15 are unused inputs in SPI mode: to ground.\n"
        "4. R61 to R64: 58 mA in total, 124 mA at worst (budget section 5).\n    Never fit 68 ohm: it passes 160 mA at the top of the rail.\n"
        "5. R7 keeps the backlight off in reset.\n"
        "6. J2's fitting nails are soldered to ground.",
        18, 51, 1.6)
    s.box(16, 110, 140, 146, "Layout")
    s.text("R21 at module pin 20.\nNo bare copper, no open vias and no test pads\nunder the display tail.\nNo copper in the two areas beside J2's nails that\nMolex keeps free (drawing p.2, detail P; the\nfootprint has rule areas there).", 18, 116, 1.5, bold=True)
    s.box(16, 158, 230, 182, "Test pads")
    for i, (n, net, kind, name) in enumerate(((20, "LCD_SCLK", "g", ""), (21, "LCD_MOSI", "g", ""), (22, "LCD_CS", "g", ""), (23, "LCD_DC", "g", ""),
                                              (24, "LCD_RES", "g", ""), (25, "LCD_SDO", "g", ""), (26, "LCD_TE", "g", ""), (27, "BL_GATE", "l", ""),
                                              (28, "BL_DRAIN", "l", ""), (7, "GND", "p", "GND at J2"))):
        tp(s, n, net, 34 + 20 * i, 167, 1.5 if n == 7 else 1.0, kind, name)


# ------------------------------------------------------------------------------------------------ 5 audio
def audio(s: Sheet) -> None:
    s.box(20, 16, 310, 100, "Class D amplifier, bridge-tied output")
    u5 = part(s, "U5", "U5", 150, 60, ref_at=(3, -14.6, "l"), val_at=(3, -13.1, "l"), why="I2S amplifier, 12 dB")
    for p, net in ((16, "I2S_BCLK"), (14, "I2S_LRCLK"), (1, "I2S_DOUT")):
        s.w((96, u5.p(p)[1]), u5.p(p))
        s.glab(net, 96, u5.p(p)[1], "l", "input")
    r8 = part(s, "R8", "5.1k", 112, u5.p(4)[1], rot=90, why="series; picks the left channel when AMP_SD is high", ref_at=(-3, 1.8, "l"), val_at=(1, 1.8, "l"))
    s.w((96, u5.p(4)[1]), r8.p(1))
    s.glab("AMP_SD", 96, u5.p(4)[1], "l", "input")
    s.w(r8.p(2), u5.p(4))
    s.lab("AMP_SD_MODE", 120, u5.p(4)[1])
    s.w(u5.p(2), (134, u5.p(2)[1]), (134, 74))
    s.gnd(134, 74)
    for p in (3, 11, 15, 17):
        s.w(u5.p(p), (u5.p(p)[0], 80))
    s.w((144, 80), (156, 80))
    s.gnd(150, 80)
    s.nc(*(u5.p(p) for p in (5, 6, 12, 13)))
    s.w(u5.p(7), (148, 30))
    s.w(u5.p(8), (152, 30))
    s.w((148, 30), (206, 30))
    s.pwr("5V0", 148, 30)
    c5 = v(s, "C5", "C10u", 176, 36, "at U5 VDD")
    c9 = v(s, "C9", "C100n", 206, 36, "at U5 VDD")
    for c in (c5, c9):
        s.w((c.x, 30), c.p(1))
        s.gnd(*c.p(2))
    y1, y2 = u5.p(9)[1], u5.p(10)[1]
    j3 = part(s, "J3", "J3", 206, y1, ref_at=(2.5, -1.2, "l"), val_at=(2.5, 0.6, "l"), why="speaker plug")
    s.w(u5.p(9), j3.p(1))
    s.w(u5.p(10), j3.p(2))
    s.lab("SPK_P", 174, y1)
    s.lab("SPK_N", 174, y2 + 0)
    ls = part(s, "LS1", "LS1", 262, y1, ref_at=(5, -1, "l"), val_at=(5, 0.8, "l"), why="speaker, off the board; pin 1 = the terminal marked +")
    s.w((244, y1), ls.p(1))
    s.w((244, y2), ls.p(2))
    s.lab("SPK_P", 244, y1)
    s.lab("SPK_N", 244, y2)
    s.text("J3 mates with JST XHP-2 and two SXH-001T-P0.6 contacts.\nLS1 is off the board: leads soldered to its tabs.\nThe two leads carry a bridged output: never ground one.", 200, 70, 1.6)
    s.box(20, 104, 310, 124, "Test pads")
    for i, (n, net, kind, name) in enumerate(((29, "I2S_BCLK", "g", ""), (30, "I2S_LRCLK", "g", ""), (31, "I2S_DOUT", "g", ""), (32, "AMP_SD", "g", ""),
                                              (6, "GND", "p", "GND at U5"))):
        tp(s, n, net, 44 + 24 * i, 112, 1.5 if n == 6 else 1.0, kind, name, "")
    s.box(20, 128, 310, 176, "Why it is built this way")
    s.text(
        "1. U5 runs straight from 5V0. The eFuse switches off above 5.592 to 5.878 V, under the amplifier's 6 V absolute maximum (adi-MAX98357A p.4).\n"
        "2. GAIN_SLOT to ground = 12 dB (Table 8). Firmware limits the average to 1.5 W (rule F7).\n"
        "3. AMP_SD low = off. The chip has its own 100 k pull-down, and GPIO47 has no pull in reset, so the amplifier stays off until the firmware starts. High through 5.1 k = left channel (Table 5).\n"
        "4. No output filter: LS1 has 0.6 mH, the amplifier needs at least 10 µH (p.33). Keep the leads short.\n"
        "5. The exposed pad is not connected inside the chip; it goes to the ground plane for heat (p.15).\n"
        "6. I2S_DOUT is the module's data output and the amplifier's DIN: one net.",
        22, 133, 1.6)
    s.text("Layout: C5 and C9 at pins 7 and 8. Speaker tracks short, side by side, away from the antenna. Ground beside AMP_SD_MODE.", 22, 160, 1.6, bold=True)


# ------------------------------------------------------------------------------------------------ 6 keypad
def keypad(s: Sheet) -> None:
    def lines(y0: float, esd: str, first_r: int, side: str, what: str, pull: bool) -> None:
        u = part(s, esd, "ESD", 78, y0 + 8, ref_at=(-6, -12.6, "l"), val_at=(-6, -11.1, "l"), why=f"ESD protection, {what}")
        for i, (pin, out) in enumerate(((1, 10), (2, 9), (4, 7), (5, 6))):
            yy = u.p(pin)[1]
            net = f"KEY_{side}{i}"
            r = part(s, f"R{first_r + i}", "49R9", 42, yy, rot=90, why="limits the ESD current into the module", ref_at=(-4, -1.6, "l"), val_at=(0, -1.6, "l"))
            s.w((30, yy), r.p(1))
            s.glab(net, 30, yy, "l", "input" if side == "ROW" else "output")
            s.w(r.p(2), u.p(pin))
            s.lab(f"SW_{side}{i}", 58, yy)
            if pull:
                rp = v(s, f"R{30 + i}", "2.2k", 130 - 13 * i, y0 - 12, "column pull-up; contact current 1.21 to 1.53 mA", dx=1.4)
                s.w(u.p(out), (rp.x, yy), rp.p(2))
                s.w(rp.p(1), (rp.x, y0 - 17))
                s.w((rp.x, yy), (143, yy))
            else:
                s.w(u.p(out), (128, yy))
            s.lab(f"SW_{side}{i}", 143 if pull else 128, yy, "l")
        s.gnd(u.p(3)[0], u.p(3)[1], left=True)
        s.w(u.p(8), (89, u.p(8)[1]))
        s.gnd(89, u.p(8)[1])
        if pull:
            s.w((91, y0 - 17), (130, y0 - 17))
            s.pwr("3V3", 91, y0 - 17)

    s.box(10, 12, 146, 46, "Rows: open drain, one pulled low at a time")
    lines(24, "U7", 22, "ROW", "rows", False)
    s.box(10, 50, 146, 108, "Columns: inputs with pull-ups")
    lines(80, "U8", 26, "COL", "columns", True)

    s.box(150, 12, 320, 134, "Key matrix, seen from the front")
    cx = [174, 214, 254, 294]
    cy = [34, 62, 90, 118]
    for c in range(4):
        s.w((cx[c] + 12, 17), (cx[c] + 12, cy[3] + 1))
        s.lab(f"SW_COL{c}", cx[c] + 12, 17, "d")
    for r in range(4):
        s.w((153, cy[r] - 7), (cx[3] - 9, cy[r] - 7))
        s.lab(f"SW_ROW{r}", 153, cy[r] - 7)
        for c in range(4):
            n = 4 * r + c
            key = KEYS[n]
            x, yy = cx[c], cy[r]
            sw = part(s, f"SW{n + 1}", "SW", x, yy, ref_at=(-3, -4.2, "l"), val_at=(0, 0, "c"), hide_value=True, why=f"key {key}",
                      fields={"Key": key, "Key top": KEY_TOP.get(key, KEY_TOP_DEFAULT)})
            s.text(key if key != "." else "point", x + 2, yy - 5, 1.6, bold=True)
            s.w((x - 9, yy - 7), (x - 9, yy + 1), sw.p(2))
            s.w((x - 9, yy - 1), sw.p(1))
            s.w(sw.p(3), (x + 12, yy - 1))
            s.w(sw.p(4), (x + 12, yy + 1))
            s.gnd(*sw.p(5))

    s.box(10, 138, 320, 158, "Test pads, on the module side of the 49.9 ohm resistors")
    for i in range(8):
        net = f"KEY_ROW{i}" if i < 4 else f"KEY_COL{i - 4}"
        tp(s, 33 + i, net, 40 + 24 * i, 147, 1.0, "g")
    s.box(10, 162, 230, 206, "Why it is built this way")
    s.text(
        "1. The B3W-4150 needs 1 to 50 mA at 3 to 24 V (aratas-omron-B3W p.2). 2.2 k to 3V3 gives 1.21 to 1.53 mA.\n"
        "2. Pressed level at most 0.40 V; the module reads low below 0.78 V.\n"
        "3. Contacts 1-2 and 3-4 are joined inside the switch (p.5); both pads of each pair are used. Terminal 5 is the metal frame: to ground.\n"
        "4. The arrays stand at the switches, the 49.9 ohm resistors between them and the module.\n"
        "5. U7 carries the rows, U8 the columns. The four lines of one array may be swapped for layout.\n"
        "6. Key tops: B32-1310 black; CLEAR B32-1330 yellow, CANCEL B32-1380 red, ENTER B32-1350 green.",
        12, 167, 1.6)
    s.text("Layout: 1.6 mm board, thermal relief on every switch pad.", 12, 193, 1.6, bold=True)


BUILDERS = {"power-input": power_input, "buck-reset": buck_reset, "module": module, "display": display,
            "audio": audio, "keypad": keypad}
