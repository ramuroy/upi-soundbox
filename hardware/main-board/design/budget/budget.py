#!/usr/bin/env python3
"""Paper budget for the main board design record. Standard library only.

Run:  python3 -I budget.py > budget-output.txt
Every check prints PASS or FAIL with its margin. The exit code is 1 if any check fails.
"NOTE" lines are not guarantees: they rest on typical data or on a stated assumption.

Citations are "file p.N" = PDF page N of hardware/main-board/datasheets/<file>.
"""
import math
import sys

FAILS = []
COUNT = 0


def head(t):
    print("\n" + t + "\n" + "-" * len(t))


def check(name, value, limit, sense, unit="", scale=1.0, nd=3):
    """sense '<' : value must be below limit; '>' : value must be above limit."""
    global COUNT
    COUNT += 1
    margin = (limit - value) if sense == "<" else (value - limit)
    ok = margin > 0
    if not ok:
        FAILS.append(name)
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {value*scale:.{nd}f} {sense} {limit*scale:.{nd}f} {unit}"
          f"  (margin {margin*scale:.{nd}f} {unit})")


def note(t):
    print("NOTE  " + t)


# ---------------------------------------------------------------- constants
# Resistor allowances. KOA RK73H 1 %: passives-selection.md (tolerance + 100 ppm/K + solder / + life)
K_NEW, K_EOL = 0.016, 0.036
# Susumu RG1608P-xxx-B: 0.1 % + 25 ppm/K x 60 K + 0.1 % drift (susumu-RG-catalog-partition01.pdf p.1)
RG = 0.001 + 25e-6 * 60 + 0.001

# U2 TPS25974LRPWR, ti-TPS2597-SLVSGG5D.pdf
EF_VIN_ABS, EF_PIN_ABS = 28.0, 6.5                          # p.5
EF_SLEW_UP, EF_SLEW_DOWN = 100.0, 10.0                      # p.5, V/us
EF_VIN_REC, EF_DVDT_CAP_ADD, EF_ITIMER_CAP = 23.0, 5.0, 4.0  # p.5
VR, VF, ILK = (1.183, 1.228), (1.076, 1.120), 0.1e-6         # p.7-8, UVLO and OVLO alike
ILIM = (1.55, 1.905)                                         # p.7, tested at RILM 3.32 k
IFLT_SHORT = 3.1                                             # p.7, ILM shorted
RON = 18.3e-3                                                # p.7 (25 C)
IDVDT = (1.4e-6, 3.4e-6, 5.7e-6)                             # p.8
IT_I, IT_DV = (1.5e-6, 2.72e-6), (1.286, 1.741)              # p.8
R_EN_T, R_EN_B = 499e3, 200e3
R_OV_T, R_OV_B = 43.2e3, 11.5e3
C_10N, C_4N7 = 10e-9, 4.7e-9        # C14 and C17; C12 and C13 (GCJ188 X7R: x 0.85 to x 1.1)
USB_MAX, USB_MIN = 5.5, 4.75                                 # vSafe5V
AMP_ABS, AMP_REC = 6.0, 5.5                                  # adi-MAX98357A-MAX98357B-rev16.pdf p.4, p.5
FAULT_V = 21.0                                               # 20 V source + 5 %

# U3 TPS629210DRLR, ti-TPS629210-SLVSGE0B.pdf
VFB, IFB = (0.6 * (1 - 0.011), 0.6 * (1 + 0.0075)), 100e-9   # p.6
BUCK_VIN_REC, BUCK_VIN_ABS = 17.0, 18.0                      # p.4
BUCK_ILIM = (1.5, 2.1)                                       # p.5
R1, R2 = 43.2e3, 10.0e3

# U4 TLV809EA29DBZR, ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf p.8
SUP_FALL = (2.93 * 0.98, 2.93 * 1.02)
SUP_RISE_MAX = 2.93 * 1.02 * 1.015
SUP_IOUT = 5e-3                                              # p.6

# U1 ESP32-S3-WROOM-1-N16, module datasheet v1.8 p.27
VOH, VOL, VIH, VIL = 0.8, 0.1, 0.75, 0.25                    # x VDD
I_ESP = 0.5
EFUSE_WRITE_MAX = 3.3                                        # ESP32-S3-v2.2 Table 5-2 note 3 p.64

IOVDD_MAX, LCD_VIH, LCD_VIL = 3.3, 0.7, 0.3                  # newhaven rev11 p.7, x IOVDD
ETA = 0.85                                                   # bound used by both reviews; TI gives typical curves only


def span(top, bot, tol):
    """Divider ratio (top+bot)/bot at both tolerance corners."""
    return 1 + top * (1 - tol) / (bot * (1 + tol)), 1 + top * (1 + tol) / (bot * (1 - tol))


# ---------------------------------------------------------------- 1
head("1. eFuse: over-voltage lockout, start threshold, pins at a 20 V source")
kmin, kmax = span(R_OV_T, R_OV_B, RG)
ov_rise = (VR[0] * kmin - ILK * R_OV_T, VR[1] * kmax + ILK * R_OV_T)
ov_fall = (VF[0] * kmin - ILK * R_OV_T, VF[1] * kmax + ILK * R_OV_T)
check("lockout never acts on a legal USB source", ov_rise[0], USB_MAX, ">", "V")
check("lockout acts below the amplifier absolute maximum", ov_rise[1], AMP_ABS, "<", "V")
print(f"      lockout trips at {ov_rise[0]:.3f}-{ov_rise[1]:.3f} V and releases at {ov_fall[0]:.3f}-{ov_fall[1]:.3f} V")
note(f"after a real trip a source that stays above {ov_fall[0]:.2f} V may keep the terminal off until it is replugged")
check("OVLO pin at the fault source", FAULT_V / kmin, EF_PIN_ABS, "<", "V")
for lbl, t in (("new", K_NEW), ("end of life", K_EOL)):
    a, b = span(R_EN_T, R_EN_B, t)
    on = (VR[0] * a - ILK * R_EN_T, VR[1] * b + ILK * R_EN_T)
    off = (VF[0] * a - ILK * R_EN_T, VF[1] * b + ILK * R_EN_T)
    check(f"turn-on below the lowest unloaded source ({lbl})", on[1], USB_MIN, "<", "V")
    check(f"turn-off below 4.4 V, the loaded 500 mA case ({lbl})", off[1], 4.4, "<", "V")
    check(f"turn-off above the buck's 3.0 V UVLO ({lbl})", off[0], 3.0, ">", "V")
    check(f"EN pin at the fault source ({lbl})", FAULT_V / a, EF_PIN_ABS, "<", "V")
check("EN top resistor, TI asks 350 k min above 5 V", R_EN_T * (1 - K_EOL), 350e3, ">", "kohm", 1e-3, 1)
check("dVdt capacitor rating (50 V) against VIN + 5 V", FAULT_V + EF_DVDT_CAP_ADD, 50.0, "<", "V")
check("fault source inside the eFuse operating range", FAULT_V, EF_VIN_REC, "<", "V")

# ---------------------------------------------------------------- 2
head("2. Hot-plug into a live source (ideal step, cable 0.3-4 uH, 30-250 mohm)")
RD_DAMP, C_INS = 2.7 / 2, (0.1e-6 * 0.85, 0.1e-6 * 1.1)      # R101 and R102 in parallel; C11
PULSE_1206 = 260.0   # W, one pulse up to 10 us, read from the chart in koa-SG73P.pdf p.2 (reference data, not a limit)
CABLES = (0.3e-6, 1e-6, 2e-6, 3e-6, 4e-6)
# C1 effective: 3.45-5.25 uF at 5 V (passives-selection.md); 2.0 uF allows for the bias loss at 20 V (typ data, taken low)
R_OV_P = R_OV_T * R_OV_B / (R_OV_T + R_OV_B)
R_EN_P = R_EN_T * R_EN_B / (R_EN_T + R_EN_B)
K_EN = 1 / span(R_EN_T, R_EN_B, K_EOL)[0]                    # highest share of VBUS at the EN pin
C_PIN = 10e-12                                               # EN pin and track, no capacitor fitted


def plug(v, l, rc, c1, c_ov, c_in=C_INS[0], dt=1e-9, t_end=60e-6, c_en=C_10N * 0.85):
    i = vc = vi = vo = ve = 0.0
    pk = slew = pr = po = fall = pe = 0.0
    k = 1 / kmin
    for _ in range(int(t_end / dt)):
        ir = (vi - vc) / RD_DAMP
        dv = (i - ir) / c_in
        i += dt * (v - vi - rc * i) / l
        vi += dt * dv
        vc += dt * ir / c1
        vo += dt * (vi * k - vo) / (R_OV_P * c_ov)
        ve += dt * (vi * K_EN - ve) / (R_EN_P * c_en)
        fall = max(fall, -dv)
        pk, slew, pr, po, pe = max(pk, vi), max(slew, dv), max(pr, ir * ir * RD_DAMP), max(po, vo), max(pe, ve)
    return pk, slew / 1e6, pr, po, fall / 1e6, pe


def worst(v, c1s, c_ov=C_4N7 * 0.85, c_en=C_10N * 0.85):
    r = [plug(v, l, rc, c, c_ov, ci, c_en=c_en) for l in CABLES for rc in (0.03, 0.25) for c in c1s for ci in C_INS]
    return [max(x[n] for x in r) for n in range(6)]


for v in (USB_MAX, 12.0, FAULT_V):
    pk, sl, pr, po, fall, pe = worst(v, (2.0e-6, 5.25e-6))
    check(f"IN pin peak, {v:g} V source", pk, EF_VIN_ABS, "<", "V", nd=1)
    check(f"IN pin rising slew, {v:g} V source", sl, EF_SLEW_UP, "<", "V/us", nd=0)
    check(f"IN pin falling slew, {v:g} V source", fall, EF_SLEW_DOWN, "<", "V/us", nd=1)
    check(f"pulse in each of R101/R102, {v:g} V source, 2-4 us", pr / 2, PULSE_1206, "<", "W", nd=0)
print("      IN pin peak, 21 V source, by cable (about 0.6 to 1 uH per metre): " + ", ".join(
    f"{l*1e6:g} uH {plug(FAULT_V, l, 0.03, 2.6e-6, C_4N7)[0]:.1f}/{plug(FAULT_V, l, 0.03, 2.0e-6, C_4N7)[0]:.1f} V" for l in CABLES)
    + " (C1 2.6/2.0 uF)")
note("the inductance per metre is an estimate and C1's loss under voltage is typical data: test the live 20 V plug-in on the first board")
pe = max(pe, FAULT_V * K_EN)                                 # the ring, or the level it settles at
check("EN pin with C17 10 nF, live 21 V plug-in, end of life", pe, EF_PIN_ABS, "<", "V")
bare = worst(FAULT_V, (2.0e-6,), c_en=C_PIN)[5]
note(f"without C17 the EN pin follows the ringing to {bare:.1f} V, over its 6.5 V absolute maximum")


t_ov = R_OV_P * C_4N7 * 1.1 * math.log(1 / (1 - VR[1] * kmax / AMP_ABS))      # from 0 V, slowest
t_en = R_EN_P * (1 - K_EOL) * C_10N * 0.85 * -math.log(1 - VR[0] / (AMP_ABS * K_EN))  # from 0 V, fastest
check("at plug-in the lockout acts before EN switches on, 6.0 V source", t_ov, t_en, "<", "us", 1e6, 0)


def settle(v, l, rc, c1, c_ov):
    """Highest OVLO pin voltage over the ring and the settled value."""
    return max(plug(v, l, rc, c1, c_ov, dt=2e-9, t_end=150e-6)[3], v / kmin)


def release(v, l, rc, c1, c_out, c_ov, i0=1.0, dt=2e-9, t_end=150e-6):
    """Highest OVLO pin voltage when a load of i0 on 5V0 stops at once. The eFuse is on: C2 and C5 sit on VBUS too."""
    i, vi, k = i0, v - rc * i0, 1 / kmin
    vc, vo, po = vi, vi * k, 0.0
    for _ in range(int(t_end / dt)):
        ir = (vi - vc) / RD_DAMP
        i += dt * (v - vi - rc * i) / l
        vi += dt * (i - ir) / (C_INS[0] + c_out)
        vc += dt * ir / c1
        vo += dt * (vi * k - vo) / (R_OV_P * c_ov)
        po = max(po, vo)
    return max(po, v * k)


pin = max(settle(USB_MAX, l, 0.03, c, C_4N7 * 0.85) for l in CABLES for c in (3.45e-6, 5.25e-6))
check("lockout pin with C13 4.7 nF, plug-in at 5.5 V, does not trip", pin, VR[0], "<", "V", nd=4)


def drop(v, c_ov):
    return max(release(v, l, rc, c, co, c_ov * 0.85) for l in CABLES for rc in (0.03, 0.25) for c in (3.45e-6, 5.25e-6)
               for co in (9.4e-6, 22e-6))                    # C2 + C5: at least 4.71 uF each, 22 uF at most


check("lockout pin, 1 A load stops at once, 5.25 V source, does not trip", drop(5.25, C_4N7), VR[0], "<", "V", nd=4)
for c in (2.2e-9, C_4N7, 10e-9):
    note(f"the same at the 5.5 V limit with C13 {c*1e9:.1f} nF: {drop(USB_MAX, c):.4f} V")
note("that needs a source at exactly 5.5 V, a 4 uH cable and a load that stops at once; a trip there clears by a replug")
pin0 = max(plug(5.25, l, 0.03, c, C_PIN)[3] for l in (1e-6, 2e-6) for c in (3.45e-6,))
note(f"without C13 the lockout pin reaches {pin0:.3f} V on a 5.25 V charger (trip 1.183 V) and might not release")
q, te, tr = 15e3 * 150e-12, 330 * 150e-12, RD_DAMP * C_INS[0]     # IEC 61000-4-2 model: 150 pF, 330 ohm, 15 kV air
tp = math.log(tr / te) / (1 / te - 1 / tr)
esd = q / C_INS[0] * tr / (tr - te) * (math.exp(-tp / tr) - math.exp(-tp / te))
check("IN pin in a 15 kV static discharge to VBUS (ideal parts, no trace inductance)", USB_MAX + esd, EF_VIN_ABS, "<", "V", nd=1)
tau, resp = R_OV_P * C_4N7 * 1.1, 1.2e-6                     # response 1.2 us TYP, ti-TPS2597-SLVSGG5D.pdf p.8
note(f"C13 delays the lockout by {tau*1e6:.0f} us: a source that runs away faster than "
     f"{(AMP_ABS-ov_rise[1])/(tau+resp)/1e3:.1f} V/ms can lift the amplifier supply above 6 V for that long")

# ---------------------------------------------------------------- 3
head("3. 3.2 V rail window and the consumers")
v_lo = VFB[0] * (1 + R1 * (1 - RG) / (R2 * (1 + RG))) - IFB * R1
v_hi = VFB[1] * (1 + R1 * (1 + RG) / (R2 * (1 - RG))) + IFB * R1
print(f"      nominal {0.6*(1+R1/R2):.3f} V, DC range {v_lo:.3f}-{v_hi:.3f} V")
check("rail below 3.30 V (eFuse writes; panel IOVDD)", v_hi, min(EFUSE_WRITE_MAX, IOVDD_MAX), "<", "V")
check("rail above the highest supervisor release", v_lo, SUP_RISE_MAX, ">", "V")
check("rail above the highest supervisor trip", v_lo, SUP_FALL[1], ">", "V")
note("load-step droop and overshoot: TI gives typical scope plots only (about +44/-41 mV, 0.5 A step at 12 V in, p.35);"
     f" the margins that must cover it are {1e3*(3.3-v_hi):.0f} mV up and {1e3*(v_lo-SUP_FALL[1]):.0f} mV down")
note("supervisor may trip as low as 2.871 V, below the module's 3.0 V minimum: a slow sag between them is unprotected")
check("panel input high from the ESP32", VOH * v_lo, LCD_VIH * v_lo, ">", "V")
check("panel input low from the ESP32", VOL * v_hi, LCD_VIL * v_hi, "<", "V")
check("amplifier input high (1.3 V min)", VOH * v_lo, 1.3, ">", "V")
check("SD_MODE high through 5.1 k into 92 k (left channel > 1.5 V)", VOH * SUP_FALL[0] * 92e3 / (92e3 + 5.1e3 * 1.036), 1.5, ">", "V")
check("strap level at IM1/IM2 through 1.02 k is a logic high", v_lo * 0.83, LCD_VIH * v_lo, ">", "V")
check("backlight gate drive above the 1.45 V max threshold", VOH * SUP_FALL[0], 1.45, ">", "V")
check("CHIP_PU held low by hand through 1.02 k: supervisor current", v_hi / (1020 * (1 - K_EOL)), SUP_IOUT, "<", "mA", 1e3)

# ---------------------------------------------------------------- 4
head("4. Current: normal use, faults and the eFuse limit")
I33 = I_ESP + 0.015 + 0.0014 + 0.0061                        # module + LCD logic (NHD p.7) + LED + one row of keys


def buck_in(vin):
    return I33 * v_hi / ETA / vin


def backlight(v, vf, r=130.0, tol=K_EOL):
    return 4 * (v - vf) / (r * (1 - tol))


ilim_lo, ilim_hi = ILIM[0] / (1 + K_EOL), ILIM[1] / (1 - K_EOL)
P_AUDIO = 1.49                                               # W average, firmware-limited, 6.8 ohm
for v in (4.5, 5.0):
    amp_avg = P_AUDIO / ETA / v + 0.00335
    total_avg = buck_in(v) + backlight(v, 2.6) + amp_avg
    total_pk = buck_in(v) + backlight(v, 2.6) + 2 * P_AUDIO / ETA / v + 0.00335
    print(f"      VBUS {v:.1f} V: buck {buck_in(v):.3f} A, backlight {backlight(v,2.6):.3f} A, "
          f"total {total_avg:.2f} A average, {total_pk:.2f} A at the audio peak")
    check(f"audio peak below the lowest current limit, {v:.1f} V", total_pk, ilim_lo, "<", "A")
    check(f"audio peak below a 1.5 A source, {v:.1f} V", total_pk, 1.5, "<", "A")
check("current limit below the 3 A cable and 5 A receptacle rating", ilim_hi, 3.0, "<", "A")
print(f"      current limit {ILIM[0]:.2f}-{ILIM[1]:.3f} A at 3.32 k exactly, {ilim_lo:.2f}-{ilim_hi:.2f} A at resistor end of life")
note(f"a hard fault may draw up to {ilim_hi:.2f} A for the blanking time, above a 1.5 A source's own limit")
blank = (IT_DV[0] * C_10N * 0.85 / IT_I[1], IT_DV[1] * C_10N * 1.1 / IT_I[0])
print(f"      breaker blanking {blank[0]*1e3:.1f}-{blank[1]*1e3:.1f} ms, then the breaker latches off")
sr = [i * 1e3 / IDVDT[1] * 3300 / (C_4N7 * 1e12) * f for i, f in ((IDVDT[0] / 1e3, 1 / 1.1), (IDVDT[2] / 1e3, 1 / 0.85))]
inrush = sr[1] * 22.4e-6 * 1e3
check("start-up charging current", inrush, 0.1, "<", "mA", 1e3, 1)
print(f"      output ramp {sr[0]:.2f}-{sr[1]:.2f} V/ms: {5/sr[1]:.0f}-{5/sr[0]:.0f} ms to 5 V")
v = 4.4
left = 0.5 - 0.355 * v_hi / ETA / v - backlight(v, 2.8) * 0.25
note(f"500 mA source at 4.4 V: Wi-Fi burst (355 mA typ) and 25 % backlight leave {left*1e3:.0f} mA for audio; "
     f"with Espressif's 0.5 A sizing figure the buck alone takes {0.5*v_hi/ETA/v:.2f} A. Best effort, not guaranteed")
vmax = ov_rise[1]
check("eFuse heat at the highest limit, 71.8 K/W, 60 C ambient (Tj)", 60 + ilim_hi**2 * RON * 1.6 * 71.8, 125.0, "<", "C", nd=1)
note("x 1.6 on RON is an allowance for temperature: TI states RON at 25 C only")

# ---------------------------------------------------------------- 5
head("5. Backlight, 4 x 130 ohm, rail up to the lockout ceiling")
for vf in (2.8, 2.4, 2.0):
    check(f"total current at Vf {vf} V", backlight(vmax, vf), 0.160, "<", "mA", 1e3, 1)
check("resistor power, 0.25 W part", ((vmax - 2.0) / (130 * (1 - K_EOL)))**2 * 130 * (1 + K_EOL), 0.25, "<", "W")
note("160 mA is Newhaven's typical operating point and life-test current (rev11 p.7); no maximum is published")

# ---------------------------------------------------------------- 6
head("6. Speaker in an amplifier or firmware fault (full DC or square wave)")
RDC = 7.2                                                    # visaton.de product page, nominal
RMIN = RDC * 0.8                                             # ASSUMED -20 %, no tolerance is published
pf = vmax**2 / RMIN
check("FRS 7 at the lockout ceiling, coil -20 % (rated 8 W)", pf, 8.0, "<", "W", nd=2)
check("same at 5.5 V", 5.5**2 / RMIN, 8.0, "<", "W", nd=2)
note(f"VBUS total in this fault at {vmax:.2f} V: {buck_in(vmax)+backlight(vmax,2.6)+vmax/RMIN/0.9:.2f} A; the breaker may or may not open")
note("8 W is a noise-power rating; a stalled coil at DC is not covered by any Visaton figure")
p_pui = vmax**2 / 5.44
print(f"      for comparison PUI AS06608PS-R (4 W rated, 5 W max) without a resistor: {p_pui:.1f} W; "
      f"with 2.2 ohm: {(vmax/(5.44+2.2*0.95))**2*5.44:.1f} W, and at most {vmax**2/4/(2.2*0.95):.1f} W for any coil")
print(f"      shorted lead with 2.2 ohm fitted: up to {(ilim_hi-0.3)*5.0*0.9:.0f} W in the resistor before the breaker acts; "
      "a 2 W fusible part needs 50 W to open")

# ---------------------------------------------------------------- 7
head("7. USB-C detection: Rd 5.1 k, 100 k / 100 k, 0.1 uF")
BAND = {"default": (0.25, 0.61), "1.5 A": (0.70, 1.16), "3.0 A": (1.31, 2.04)}   # Type-C R2.0 Table 4-36
kd = (0.5 * (1 - K_NEW), 0.5 * (1 + K_NEW))
rd = [5100 * s for s in (1 - K_EOL, 1 + K_EOL)]
par = lambda a, b: a * b / (a + b)
check("Rd seen by the source, lowest (limit -10 %)", par(rd[0], 200e3 * (1 - K_EOL)), 4590.0, ">", "ohm", nd=0)
check("Rd seen by the source, highest (limit +10 %)", par(rd[1], 200e3 * (1 + K_EOL)), 5610.0, "<", "ohm", nd=0)
check("ADC pin with a 3 A source, start-up rule 1.4 V", BAND["3.0 A"][1] * kd[1], 1.4, "<", "V")
check("ADC pin with CC shorted to 5.5 V", 5.5 * kd[1], v_lo + 0.3, "<", "V")
th = 0.328
err = 0.006 + 0.0033 + 50e-9 * 50e3
check("decision level above 'default'", th - err, BAND["default"][1] / 2, ">", "mV", 1e3, 1)
check("decision level below '1.5 A'", th + err, BAND["1.5 A"][0] / 2, "<", "mV", 1e3, 1)
note("the ADC error (6 mV) is given at 25 C only: a reading within 15 mV of 328 mV counts as 'default'")
note(f"CC shorted to 20 V: {(20*kd[1]-v_hi-0.3)/50e3*1e3:.2f} mA into the pin through 50 k")

# ---------------------------------------------------------------- 8
head("8. Keypad: 2.2 k pull-ups, 49.9 ohm in every line")
RPU, RS = 2200.0, 49.9
imin = (v_lo - VOL * v_lo) / (RPU * (1 + K_EOL) + RS * (1 + K_EOL) + 0.2)
imax = v_hi / (RPU * (1 - K_EOL))
check("contact current, lowest (B3W 1 mA min)", imin, 1e-3, ">", "mA", 1e3)
check("open-contact voltage (B3W 3 V min, B3W sheet p.2)", v_lo, 3.0, ">", "V")
check("contact current, highest (B3W 50 mA max)", imax, 50e-3, "<", "mA", 1e3)
old = (v_lo - VOL * v_lo) / (2700 * (1 + K_EOL) + RS * (1 + K_EOL) + 0.2)
note(f"with the earlier 2.7 k the lowest contact current on this rail would be {old*1e3:.3f} mA")
check("pressed level at the input", VOL * v_hi + imax * (RS * (1 + K_EOL) + 0.2), VIL * v_lo, "<", "V")
check("two keys, one row driven high by mistake", v_hi / (2 * RS * (1 - K_EOL)), 50e-3, "<", "mA", 1e3, 1)

# ---------------------------------------------------------------- 9
head("9. Capacitance and coil")
check("sink bulk capacitance, lowest (Type-C 1 uF)", 3.45, 1.0, ">", "uF", nd=2)
check("sink bulk capacitance, highest (Type-C 10 uF)", 5.25 + 0.11, 10.0, "<", "uF", nd=2)
check("buck input capacitance, effective", 4.71, 3.0, ">", "uF", nd=2)
check("buck output capacitance, lowest", 27.6, 10.0, ">", "uF", nd=1)
check("buck output capacitance, highest, with 22 uF in the module", 50.0 + 22 * 1.2, 100.0, "<", "uF", nd=1)
check("buck input at the lockout ceiling", vmax, BUCK_VIN_REC, "<", "V")
ipk = I33 + (vmax - v_lo) * (v_lo / vmax) / (2.2e-6 * 0.8 * 2.2e6) / 2
check("coil peak in normal use below the lowest switch limit", ipk, BUCK_ILIM[0], "<", "A")
check("coil saturation (3.3 A) above the highest limit + 50 ns overshoot", BUCK_ILIM[1] + vmax / (2.2e-6 * 0.8) * 50e-9, 3.3, "<", "A")

print(f"\n{COUNT} checks, {len(FAILS)} failed" + (": " + "; ".join(FAILS) if FAILS else ""))
sys.exit(1 if FAILS else 0)
