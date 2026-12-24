#!/usr/bin/env python3
"""Calculations for the paper review of the power and USB-C section (2026-12-25).

Standard library only. Run:  python3 power-review-calc.py > power-review-calc-output.txt
Every input is a datasheet value; the source is named beside it.
"typ" marks a typical-only value (no guaranteed limit exists in the datasheet).
"""
import math

def h(t):
    print("\n" + "=" * 78 + "\n" + t + "\n" + "=" * 78)

# ---------------------------------------------------------------------------
h("1. TPS259531 current limit (SLVSE57C p.7 table, p.21 Eq. 4)")
def ilim_nom(r): return 2000.0 / r + 0.04
# guaranteed rows: RILM -> (min, typ, max)
rows = {487: (3.87, 4.17, 4.42), 1780: (1.09, 1.17, 1.24), 4420: (0.46, 0.49, 0.52)}
for r, (lo, ty, hi) in rows.items():
    print(f"  tested row RILM={r:5d} ohm: eq gives {ilim_nom(r):.3f} A; table {lo}/{ty}/{hi} A "
          f"-> min/typ={lo/ty:.3f} max/typ={hi/ty:.3f}")
worst_lo = min(lo / ty for lo, ty, hi in rows.values())
worst_hi = max(hi / ty for lo, ty, hi in rows.values())
for r in (1020.0, 1470.0):
    rl, rh = r * 0.99, r * 1.01          # 1 % resistor
    print(f"  RILM={r:.0f} ohm 1%: nominal {ilim_nom(r):.3f} A; "
          f"interpolated range {ilim_nom(rh)*worst_lo:.3f} .. {ilim_nom(rl)*worst_hi:.3f} A "
          f"(row ratios {worst_lo:.3f}/{worst_hi:.3f}; not a tested point)")

# ---------------------------------------------------------------------------
h("2. TPS259531 EN/UVLO divider 200k/100k (SLVSE57C p.8: VUVLO(R) 1.13-1.27, (F) 1.03-1.17, IEN +-0.1 uA)")
r1, r2, tol = 200e3, 100e3, 0.01
kmin = 1 + r1 * (1 - tol) / (r2 * (1 + tol))
kmax = 1 + r1 * (1 + tol) / (r2 * (1 - tol))
leak = 0.1e-6 * r1 * (1 + tol)
print(f"  divider gain VIN/VEN: {kmin:.4f} .. {kmax:.4f}; leakage shift +-{leak*1e3:.0f} mV at VIN")
print(f"  turn-on  VIN: {1.13*kmin-leak:.3f} .. {1.27*kmax+leak:.3f} V   (report: 3.39-3.81)")
print(f"  turn-off VIN: {1.03*kmin-leak:.3f} .. {1.17*kmax+leak:.3f} V   (report: 3.09-3.51)")
for vin in (5.5, 12, 18, 20):
    print(f"  VIN={vin:4.1f} V -> EN = {vin/kmax:.2f} .. {vin/kmin:.2f} V  (recommended max 6 V, abs max 7 V, p.5)")

# ---------------------------------------------------------------------------
h("3. TPS259531 overvoltage clamp: dissipation and junction temperature")
print("  VCLAMP 5.2-5.7 V at 10 mA (p.7); VOVC 5.5-5.9 V (p.7): below VOVC the output follows the input,")
print("  so the 5V0 rail ceiling is 5.9 V, not 5.7 V.  RthJA 65.6 C/W (p.6, JEDEC board).  TSD 157 C typ (p.8).")
rth, tsd, ta = 65.6, 157.0, 60.0
print(f"  power that reaches TSD(typ) at Ta={ta:.0f} C: {(tsd-ta)/rth:.2f} W ; at 25 C: {(tsd-25)/rth:.2f} W")
loads = (("in reset (LCD+buck IQ+LED), est", 0.02), ("idle, Wi-Fi on, backlight on, est", 0.20),
         ("speaking, normal worst case", 1.00))
print(f"  {'VIN':>5} | " + " | ".join(f"{n[:34]:>34}" for n, _ in loads))
for vin in (6.0, 9.0, 12.0, 15.0, 18.0, 20.0):
    cells = []
    for _, i in loads:
        p = (vin - 5.2) * i
        tj = ta + p * rth
        cells.append(f"{p:5.2f} W  Tj {tj:6.0f} C {'TSD' if tj >= tsd else ('>125' if tj > 125 else 'ok  ')}".rjust(34))
    print(f"  {vin:5.1f} | " + " | ".join(cells))

# ---------------------------------------------------------------------------
h("4. Inrush at plug-in (SLVSE57C p.8 SRon typ; p.21 Eq.3; SLVSAM2E p.11 soft start 'about 25 mV/us')")
c5v = 10e-6 + 10e-6 + 0.1e-6            # C2 + C5 + 0.1 uF, nominal, on the 5V0 rail
c3v = 22e-6 + 22e-6                     # C3 + C4 nominal (module's own capacitors not counted)
print(f"  5V0 capacitance nominal {c5v*1e6:.1f} uF; 3V3 capacitance nominal {c3v*1e6:.0f} uF (+ module)")
for name, sr in (("dVdt open, 5 V (typ)", 21.9), ("dVdt open, 12 V (typ)", 38.2), ("CdVdt 10 nF", 42000 / 10000),
                 ("CdVdt 22 nF", 42000 / 22000), ("CdVdt 47 nF", 42000 / 47000)):
    i = c5v * sr * 1e3
    print(f"  {name:24s}: slew {sr:5.2f} V/ms -> cap current {i*1e3:6.1f} mA, ramp to 5 V in {5/sr:5.2f} ms, "
          f"charge above 100 mA: {max(0, i-0.1)*(5/sr)*1e-3*1e6:6.1f} uC")
qc1 = 4.7e-6 * 5.0
i_ss = c3v * 25e-3 / 1e-6
e3 = 0.5 * c3v * 3.3 ** 2
print(f"  C1 4.7 uF direct on VBUS: {qc1*1e6:.1f} uC (USB 2.0 7.2.4.1 allows the equivalent of 10 uF: 50 uC)")
print(f"  buck soft start: {c3v*1e6:.0f} uF x 25 mV/us = {i_ss:.2f} A inductor current for {3.3/25e-3:.0f} us (typ);")
print(f"    ILIMF min 1.45 A (12 V, 25 C) -> the start may run in current limit, which is allowed")
print(f"    energy into 3V3 caps {e3*1e6:.0f} uJ -> about {e3/0.85/5*1e6:.0f} uC from 5 V, {e3/0.85/3.0*1e6:.0f} uC if the buck starts at 3 V")

# ---------------------------------------------------------------------------
h("5. Hot-plug overshoot on VBUS: series R-L (cable) into the input network")
print("  Model: ideal step, cable R and L, eFuse still off. 'X7R' uses an ASSUMED curve")
print("  C(v) = C0 x (0.25 + 0.75/(1+(v/10)^2)): about -15 % at 5 V, -45 % at 12 V, -65 % at 25 V.")
print("  It is an illustration of the DC-bias effect, not a datasheet curve (no capacitor MPN is chosen yet).")
def sim(vs, l, rc, c1, cs=0.0, rs=1.0, nonlinear=False, esr=0.005, vk=None):
    dt, n = 2e-9, 40000
    i = v1 = v2 = 0.0
    peak = 0.0
    for _ in range(n):
        c1e = c1 * (0.25 + 0.75 / (1 + (v1 / 10.0) ** 2)) if nonlinear else c1
        if vk:
            c1e = c1 / (1 + (v1 / vk) ** 2)
        isn = (v1 - v2) / rs if cs else 0.0
        vn = v1 + (i - isn) * esr                     # node voltage incl. ESR of C1
        di = (vs - i * rc - vn) / l
        i += di * dt
        v1 += (i - isn) / c1e * dt
        if cs:
            v2 += isn / cs * dt
        peak = max(peak, v1 + (i - isn) * esr)
    return peak
nets = (("report: 4.7 uF only (linear C)", dict(c1=4.7e-6)),
        ("report: 4.7 uF only (assumed X7R)", dict(c1=4.7e-6, nonlinear=True)),
        ("selected C1 GCJ32ER71H475KA12L alone (fit, see note)", dict(c1=4.7e-6 * 0.9, vk=26.0)),
        ("fix: 0.1 uF + (4.7 uF in series 1 ohm)", dict(c1=0.1e-6, cs=4.7e-6, rs=1.0)),
        ("TI SLUAAL8: 0.1 uF + (2.2 uF + 2 ohm)", dict(c1=0.1e-6, cs=2.2e-6, rs=2.0)))
cables = ((0.3e-6, 0.03), (1.0e-6, 0.05), (1.0e-6, 0.15), (2.0e-6, 0.10), (2.0e-6, 0.25))
worst = {}
for name, kw in nets:
    print(f"  {name}")
    for vs in (5.5, 9.0, 12.0, 20.0):
        pk = [sim(vs, l, rc, **kw) for l, rc in cables]
        worst[(name, vs)] = max(pk)
        print(f"    step {vs:4.1f} V: peak " + "  ".join(f"{p:5.1f}" for p in pk) +
              f"  V  -> worst {max(pk):5.1f} V = {max(pk)/vs:.2f} x")
print("    (cable cases L/R: " + ", ".join(f"{l*1e6:.1f} uH/{rc*1e3:.0f} mohm" for l, rc in cables) + ")")
print("  Note on the selected C1: C(v) = 4.23 uF / (1+(v/26)^2) is fitted to the passives note's Murata figures")
print("  (-1 % at 5 V, -36 % at 20 V, typ); beyond 20 V it is an extrapolation.")
print("  Limits: TPS259531 IN abs max 20 V (p.5); TPS25947 IN abs max 28 V (SLVSFC9C p.7).")

# ---------------------------------------------------------------------------
h("6. TPS62162 buck (SLVSAM2E)")
l_min, fsw = 2.2e-6 * 0.8, 2.25e6
for vin, f in ((5.9, fsw), (5.0, fsw), (4.0, 1.1e6)):
    dil = 3.3 * (1 - 3.3 / vin) / (l_min * f)
    print(f"  VIN {vin} V, fsw {f/1e6:.2f} MHz (typ, Fig.21): ripple {dil:.2f} A pp; peak at 0.52 A load {0.52+dil/2:.2f} A; "
          f"PSM below {dil/2:.2f} A")
for vin, vout in ((5.9, 3.3), (5.9, 0.0)):
    print(f"  current-limit peak, VIN {vin} V, VOUT {vout} V: 2.45 + ({vin}-{vout})*30ns/1.76uH = "
          f"{2.45 + (vin - vout) * 30e-9 / l_min:.2f} A  (2.45 A is the 12 V / 25 C max only, p.6)")
print("  inductor DFE252012F-2R2M=P2 (Murata JETE243A-0017D-01 p.2): 3.3 A (-30 % L) max, 2.3 A (40 C rise), 82 mohm max")
print(f"  output: 3.3 V -3.5 % .. +4 % in power-save = {3.3*0.965:.3f} .. {3.3*1.04:.3f} V; "
      f"PWM +-3 % = {3.3*0.97:.3f} .. {3.3*1.03:.3f} V (p.6)")
print("  limits on this rail: ESP32-S3 3.0-3.6 V; <= 3.3 V on VDD3P3_CPU while writing eFuses")
print("    (ESP32-S3 datasheet v2.2 Table 5-2 note 3); NHD panel IOVDD max 3.3 V (rev 11 p.7).")
for name, vn, lo, hi, rt in (("TPS629210, FB divider 1 % resistors", 3.20, -0.011, 0.0075, 0.01),
                             ("TPS629210, FB divider 0.1 % resistors", 3.25, -0.011, 0.0075, 0.001)):
    dv = 2 * rt * (1 - 0.6 / vn)
    print(f"  candidate {name}: {vn:.2f} V set -> {vn*(1+lo)*(1-dv):.3f} .. {vn*(1+hi)*(1+dv):.3f} V "
          f"(VFB -1.1/+0.75 %, SLVSGE0B p.6)")
for i in (0.376, 0.521):
    for rhs in (0.43, 0.60, 0.72):
        print(f"  dropout: VIN(min) for 3.3 V at {i:.3f} A with RDS(on) {rhs:.2f} ohm + DCR 0.082: "
              f"{3.3 + i * (rhs + 0.082):.2f} V at the buck, {3.3 + i * (rhs + 0.082) + 1.0 * 0.058:.2f} V at VBUS (1 A through 58 mohm eFuse)")
print("  (RDS(on) high side: 600 mohm max at VIN >= 6 V, 430 mohm typ at 3 V, no max below 6 V, p.6; 0.72 is the report's estimate)")

# ---------------------------------------------------------------------------
h("7. TLV809EA29 supervisor (SLVSES2J p.8-9)")
vit_lo, vit_hi = 2.93 * 0.98, 2.93 * 1.02
print(f"  reset asserts between {vit_hi:.3f} and {vit_lo:.3f} V falling; releases at most {vit_hi*1.015:.3f} V rising")
print(f"  buck minimum {3.3*0.965:.3f} V -> margin to release {3.3*0.965 - vit_hi*1.015:.3f} V")
print(f"  3.08 V option would release at up to {3.08*1.02*1.015:.3f} V: above the buck minimum, so it could hold reset for ever")
for name, c, i in (("unplug, Wi-Fi receiving", 42e-6, 0.12), ("unplug during Wi-Fi TX peak", 42e-6, 0.40)):
    dvdt = i / c
    print(f"  {name}: rails fall {dvdt/1e3:.1f} V/ms (C about 42 uF eff., est) -> {dvdt*50e-6*1e3:.0f} mV more during tPD_HL max 50 us; "
          f"reset is low by {vit_lo - dvdt*50e-6:.2f} V worst case (flash min 2.7 V, module p.30)")

# ---------------------------------------------------------------------------
h("8. CC sensing (Type-C R2.0 Tables 4-24, 4-25, 4-32..4-36; Espressif HDG 1.3.11)")
def par(a, b): return a * b / (a + b)
print("  A. Direct connection, Rd 5.1k 1 %: CC voltage seen by the ADC pin")
for name, kind, val, tolr in (("Default 56k +-20 %", "r", 56e3, 0.20), ("1.5 A 22k +-5 %", "r", 22e3, 0.05),
                              ("3.0 A 10k +-5 %", "r", 10e3, 0.05), ("Default 80 uA +-20 %", "i", 80e-6, 0.20),
                              ("1.5 A 180 uA +-8 %", "i", 180e-6, 0.08), ("3.0 A 330 uA +-8 %", "i", 330e-6, 0.08)):
    rd_lo, rd_hi = 5100 * 0.99, 5100 * 1.01
    if kind == "r":
        lo = 4.75 * rd_lo / (rd_lo + val * (1 + tolr)); hi = 5.5 * rd_hi / (rd_hi + val * (1 - tolr))
    else:
        lo = val * (1 - tolr) * rd_lo; hi = val * (1 + tolr) * rd_hi
    bad = "INSIDE the forbidden 1.4-2.0 V start-up window" if hi > 1.4 and lo < 2.0 else "ok"
    print(f"    {name:22s}: {lo:.3f} .. {hi:.3f} V  {bad}")
print("    Table 4-36 band for 3.0 A: 1.31-2.04 V.  Espressif: ADC pins must be <= 1.4 V or >= 2.0 V for 5 ms after CHIP_PU rises.")
bands = (("vRd-USB", 0.25, 0.61), ("vRd-1.5", 0.70, 1.16), ("vRd-3.0", 1.31, 2.04))
for label, rt, rb, rd in (("B1 (recommended). CC -- 100k -- pin -- 100k -- GND, 100 nF at the pin, Rd stays 5.1k 1 %", 100e3, 100e3, 5100.0),
                          ("B2 (alternative). CC -- 47k -- pin -- 47k -- GND, 100 nF at the pin, Rd changed to 5.36k 1 %", 47e3, 47e3, 5360.0)):
    k = rb / (rt + rb)
    print("  " + label)
    print(f"    Rd effective, ESP32 powered: {par(rd, rt+rb):.0f} ohm ({(par(rd, rt+rb)/5100-1)*100:+.1f} % from 5.1k; "
          f"with 1 % parts {(par(rd*0.99, (rt+rb)*0.99)/5100-1)*100:+.1f} .. {(par(rd*1.01, (rt+rb)*1.01)/5100-1)*100:+.1f} %; +-10 % allowed, Table 4-25)")
    print(f"    Rd effective, ESP32 unpowered with its pin clamping to 0 V (worst case): {par(rd, rt):.0f} ohm "
          f"({(par(rd, rt)/5100-1)*100:+.1f} %; +-20 % allowed while unpowered, p.235)")
    rw = par(rd * 0.99, rt * 0.99)
    print(f"    source side, unpowered worst case: 3 A source 304 uA x {rw:.0f} ohm = {304e-6*rw:.2f} V (needs >= 0.85 V, Table 4-34); "
          f"default 64 uA -> {64e-6*rw:.3f} V (needs >= 0.25 V, Table 4-32)")
    for n, lo, hi in bands:
        print(f"    {n}: CC {lo:.2f}-{hi:.2f} V -> pin {lo*k:.3f}-{hi*k:.3f} V")
    t1, t2 = (0.61 + 0.70) / 2 * k, (1.16 + 1.31) / 2 * k
    err = 0.006 + 0.01 * t1 + 50e-9 * par(rt, rb)
    print(f"    thresholds at the pin: {t1*1e3:.0f} mV and {t2*1e3:.0f} mV; half-gaps {(0.70-0.61)/2*k*1e3:.1f} mV and {(1.31-1.16)/2*k*1e3:.1f} mV")
    print(f"    error budget at {t1*1e3:.0f} mV: ADC +-6 mV (ATTEN1, 25 C, Wi-Fi off, chip datasheet Table 5-6) + ratio 1 % {0.01*t1*1e3:.1f} mV "
          f"+ leakage 50 nA x {par(rt, rb)/1e3:.1f}k {50e-9*par(rt, rb)*1e3:.1f} mV = {err*1e3:.1f} mV -> margin {((0.70-0.61)/2*k-err)*1e3:.1f} mV")
    print(f"    highest valid pin voltage {2.04*k*1.01:.2f} V (<= 1.4 V, and inside ATTEN1's 0-1100 mV); filter time constant {par(rt, rb)*100e-9*1e3:.2f} ms")
    for vcc in (4.0, 5.5, 8.5, 20.0):
        print(f"    fault: CC forced to {vcc:4.1f} V -> pin open-circuit {vcc*k:.2f} V behind {par(rt, rb)/1e3:.1f}k; "
              f"current into a clamp at 3.6 V: {max(0, (vcc*k-3.6)/par(rt, rb))*1e6:.0f} uA; Rd power {vcc**2/rd*1e3:.0f} mW")
    print(f"    firmware fault: pin driven to 3.3 V moves CC by about {3.3*par(rd, 10e3)/(rt+par(rd, 10e3))*1e3:.0f} mV (10k Rp); driven low: Rd effective {par(rd, rt):.0f} ohm")

# ---------------------------------------------------------------------------
h("9. Power budget")
v33max = 3.3 * 1.04
eta = 0.85   # report's bound; TI gives typical curves only (about 90 % typ at 5 V in, Fig. 12)
def buck_in(i33, vin): return i33 * v33max / eta / vin
i_bound = 0.5 + 0.015 + 0.001 + 4 * v33max / 2700
i_real = 0.355 + 0.015 + 0.001 + 4 * v33max / 2700
print(f"  3V3 load, design bound (module IVDD 0.5 A): {i_bound:.3f} A; with the module's 355 mA TX peak (typ, 25 C): {i_real:.3f} A")
for vin in (4.0, 4.4, 5.0, 5.5):
    print(f"    buck input at {vin} V: bound {buck_in(i_bound, vin):.3f} A, TX-peak {buck_in(i_real, vin):.3f} A, "
          f"Wi-Fi idle (0.15 A est) {buck_in(0.15, vin):.3f} A")
def bl(v, vf=2.6, r=130 * 0.99): return 4 * (v - vf) / r
print(f"  backlight 4 x 130 ohm 1 %, Vf 2.6 V (report's estimate): {bl(5.0, 3.0, 130)*1e3:.0f} mA nominal, "
      f"{bl(5.5)*1e3:.0f} mA at 5.5 V, {bl(5.7)*1e3:.0f} mA at 5.7 V, {bl(5.9)*1e3:.0f} mA at 5.9 V (real clamp ceiling)")
vpk, rsp = 4.5, 6.8
p_avg = vpk ** 2 / (2 * rsp)
i_avg = p_avg / 0.85 / 5.0 + 0.00335
i_pk = vpk ** 2 / rsp / 0.85 / 5.0 + 0.00335
print(f"  amplifier, 4.5 V peak sine into 6.8 ohm: {p_avg:.2f} W average -> supply {i_avg:.2f} A AVERAGE but {i_pk:.2f} A at each "
      f"signal peak (class D draws sin^2; 20 uF cannot smooth audio frequencies)")
print(f"  amplifier, DC or square fault: 5.5 V/6.8 = {5.5/6.8:.2f} A; at 5.9 V = {5.9/6.8:.2f} A (speaker DC resistance is not on the PUI sheet)")
norm_avg = buck_in(i_bound, 4.0) + 0.123 + i_avg
norm_pk = buck_in(i_bound, 4.0) + 0.123 + i_pk
fault = buck_in(i_bound, 5.5) + bl(5.9) + 5.9 / 6.8
print(f"  VBUS normal worst case: average {norm_avg:.2f} A (report 0.97), peak {norm_pk:.2f} A")
print(f"  VBUS firmware-fault worst case: {fault:.2f} A (report 1.40)")
print(f"  hardware faults (speaker lead short: amp limit 2.8 A typ; 3V3 short; 5V0 short): bounded only by the eFuse, max 2.14 A")
print("  500 mA source (UP-008), VBUS 4.4 V at the device:")
tx = buck_in(i_real, 4.4)
room = 0.5 - tx - 0.0003
print(f"    Wi-Fi TX peak {tx:.3f} A -> {room*1e3:.0f} mA left for backlight and sound at that instant")
for duty in (1.0, 0.5, 0.25):
    b = bl(4.4, 2.8, 130) * duty
    ia = room - b
    ppk = ia * 4.4 * 0.85
    print(f"    backlight {duty*100:3.0f} % ({b*1e3:4.0f} mA avg) -> sound peak current {ia*1e3:4.0f} mA -> {ppk/2:.2f} W average sine "
          f"({10*math.log10(max(ppk/2,1e-9)/p_avg):+.1f} dB re {p_avg:.2f} W)")
print(f"    with the 0.5 A design bound instead of 355 mA: buck input alone {buck_in(i_bound, 4.4):.3f} A -> cannot be guaranteed")

# ---------------------------------------------------------------------------
h("10. Coordinator item: EN/UVLO divider 220k/100k and other ratios (same limits as section 2)")
for rtop in (200e3, 220e3, 240e3):
    kmin = 1 + rtop * 0.99 / (100e3 * 1.01)
    kmax = 1 + rtop * 1.01 / (100e3 * 0.99)
    lk = 0.1e-6 * rtop * 1.01
    print(f"  {rtop/1e3:.0f}k/100k 1 %: on {1.13*kmin-lk:.2f}..{1.27*kmax+lk:.2f} V, off {1.03*kmin-lk:.2f}..{1.17*kmax+lk:.2f} V; "
          f"EN at 18 V <= {18/kmin:.2f} V, at 20 V <= {20/kmin:.2f} V; EN reaches 6 V at VBUS {6*kmin:.1f} V, 7 V at {7*kmin:.1f} V")
print("  A plain divider cannot give both 'on below 4.0 V' (gain max <= 3.13) and 'EN <= 6 V at 20 V' (gain min >= 3.33).")

# ---------------------------------------------------------------------------
h("11. Coordinator item: CC sensing alternatives compared")
def chk(name, r_top, r_bot, rd_par=None, extra=""):
    """Split Rd: Rd = r_top + r_bot, tap to the pin.  rd_par: separate Rd with a high-value divider."""
    if rd_par:
        rd_nom = par(rd_par, r_top + r_bot); k = r_bot / (r_top + r_bot)
        rd_low = par(rd_par, r_top)             # pin held at 0 V
        z = par(r_top, r_bot)
    else:
        rd_nom = r_top + r_bot; k = r_bot / rd_nom
        rd_low = r_top
        z = par(r_top, r_bot)
    print(f"  {name}")
    print(f"    Rd {rd_nom:.0f} ohm ({(rd_nom/5100-1)*100:+.1f} %, 1 % parts {((rd_nom*0.99)/5100-1)*100:+.1f}..{((rd_nom*1.01)/5100-1)*100:+.1f} %); "
          f"ratio {k:.3f}; pin at 3 A source {1.31*k:.2f}-{2.04*k*1.01:.2f} V (must be <= 1.4 V); source impedance at the pin {z/1e3:.2f}k")
    print(f"    pin held at 0 V: Rd becomes {rd_low:.0f} ohm ({(rd_low/5100-1)*100:+.0f} %). This matters at ATTACH (source must see Rd before it gives VBUS);")
    print(f"    it is the hard worst case of an unpowered pin clamp. A real clamp is a diode above a 0 V rail, so the real case is milder but unspecified.")
    print(f"    Once attached, a source detaches only on 'open' (Type-C R2.0 p.178), so a low glitch or a pin driven low does not cut power.")
    for nm, imin, vmin in (("default", 64e-6, 0.25), ("1.5 A", 166e-6, 0.45), ("3 A", 304e-6, 0.85)):
        v = imin * rd_low * 0.99
        print(f"      {nm:7s} source, minimum current: CC = {v:.2f} V, source needs >= {vmin:.2f} V to see a sink -> {'ok' if v >= vmin else 'READS AS NO SINK (Ra)'}")
    for rp, vopen, nm in ((10e3, 2.60, "3 A source, Rp 10k"), (56e3, 1.60, "default source, Rp 56k")):
        vcc_hi = (3.3 / r_top + 5.0 / rp) / (1 / r_top + 1 / rp + (0 if not rd_par else 1 / rd_par))
        print(f"    pin driven to 3.3 V by a firmware fault, {nm}: CC = {vcc_hi:.2f} V; source sees 'open' above {vopen:.2f} V -> "
              f"{'DETACH, VBUS removed' if vcc_hi > vopen else 'stays attached'}")
    print(f"    CC shorted to 20 V: current into the pin clamp {max(0,(20*k-3.6)/z)*1e3:.2f} mA; time constant with 100 nF {z*100e-9*1e3:.2f} ms{extra}")
chk("A. Split Rd 2.7k + 2.7k, tap to the ADC (proposed)", 2700.0, 2700.0)
chk("B. Split Rd 1.8k over 3.3k, tap to the ADC (proposed)", 1800.0, 3300.0)
chk("C. Rd 5.1k kept whole, separate 100k/100k divider to the ADC (this review)", 100e3, 100e3, rd_par=5100.0)
print("  Comparators instead of the ADC: 1 dual comparator + reference divider = at least 4 more parts; no gain over C.")
print("  One threshold only (default vs 1.5 A and above), CC = 0.655 V: pin 328 mV with ratio 0.5; the 3 A band still reaches 2.04 V at CC,")
print("  so the start-up rule still needs the divider. Dropping the 1.5 A / 3 A split saves firmware, not parts.")

# ---------------------------------------------------------------------------
h("12. Coordinator item: selected capacitors (effective values from docs/research/passives-selection.md section 3)")
print("  C1  4.7 uF 50 V: 3.45-5.25 uF effective.  Type-C sink limit 1-10 uF (R2.0 Table 4-3): ok.")
print("  C2  10 uF 16 V: 4.71-11.2 uF.  TPS62162: '10 uF is sufficient and is recommended', no minimum given (SLVSAM2E p.16).")
print("      Candidate TPS629210: effective CI minimum 3 uF (SLVSGE0B p.4): ok with 4.71 uF, margin 1.6 x.")
print("  C3+C4 22 uF 25 V X7S x 2: 27.6-50 uF (+ about 11 uF in the module).")
print("      TPS62162 Table 2 (p.14): 2.2 uH proven with 10-200 uF nominal, +-20 % assumed -> 8-240 uF: ok.")
print("      Candidate TPS629210: effective CO 10-100 uF (p.4): ok.")
print("  16 V rating of C2/C5: steady worst case on 5V0 is VOVC max 5.9 V (not 5.7 V) -> 2.7 x.")
c_eff = 2 * 4.71e-6
for ron in (0.034, 0.058):
    print(f"      output follows a fast input step with tau = RON {ron*1e3:.0f} mohm x {c_eff*1e6:.1f} uF = {ron*c_eff*1e6:.2f} us, shorter than tOVC 5 us typ:")
print("      so a fast surge on a LIVE input reaches the 5V0 rail before the clamp acts. The capacitors (16 V) are safe;")
print("      the MAX98357A (6 V abs max) is the weak part. Slow sources (USB PD slew <= 30 mV/us -> 0.15 V in 5 us) are no problem.")
c5 = 2 * 11.2e-6 + 0.1e-6
print(f"  Inrush with the real maximum 5V0 capacitance {c5*1e6:.1f} uF: dVdt open {c5*21.9e3*1e3:.0f} mA typ; CdVdt 22 nF {c5*1.909e3*1e3:.0f} mA")

# ---------------------------------------------------------------------------
h("13. Coordinator item: 3V3 window 3.034-3.300 V. TPS629210DRLR, external feedback, forced PWM")
print("  VFB 0.6 V -1.1 % / +0.75 % over VI 3-17 V and TJ -40..125 C (SLVSGE0B p.5-6); IFB <= 100 nA (p.6).")
print("  VOUT = VFB x (1 + R1/R2) + IFB x R1")
for r1, r2, tol in ((43.2e3, 10.0e3, 0.001), (43.2e3, 10.0e3, 0.01), (432e3, 100e3, 0.001), (44.2e3, 10.0e3, 0.001)):
    nom = 0.6 * (1 + r1 / r2)
    lo = 0.6 * 0.989 * (1 + r1 * (1 - tol) / (r2 * (1 + tol)))
    hi = 0.6 * 1.0075 * (1 + r1 * (1 + tol) / (r2 * (1 - tol))) + 100e-9 * r1 * (1 + tol)
    print(f"  R1 {r1/1e3:.1f}k / R2 {r2/1e3:.1f}k, {tol*100:.1f} %: nominal {nom:.3f} V; DC range {lo:.3f} .. {hi:.3f} V; "
          f"margin to 3.300 V: {(3.3-hi)*1e3:.0f} mV; to supervisor release 3.034 V: {(lo-3.034)*1e3:.0f} mV; to reset 2.989 V: {(lo-2.989)*1e3:.0f} mV"
          f"{'  (FB leakage term ' + format(100e-9*r1*1e3, '.0f') + ' mV)' if r1 > 1e5 else ''}")
print("  Not in the DC range: load regulation and load-step droop/overshoot (TI gives typical curves only).")
print("  Forced PWM (MODE/S-CONF = VIN) removes the power-save offset and ripple from the stack.")
dil = 3.2 * (1 - 3.2 / 5.9) / (1.76e-6 * 2.5e6)
print(f"  ripple current at 5.9 V in, 2.5 MHz, L min 1.76 uH: {dil:.2f} A pp; output ripple with 27.6 uF: {dil/(8*2.5e6*27.6e-6)*1e3:.1f} mV pp")
print(f"  high-side limit 1.5-2.1 A guaranteed (p.5): short-circuit peak about {2.1 + 5.9*50e-9/1.76e-6:.2f} A vs inductor 3.3 A (-30 % L): margin {3.3/(2.1 + 5.9*50e-9/1.76e-6):.2f} x")
print(f"  soft start 600-700 us (p.6): charging current for 61 uF to 3.2 V: {61e-6*3.2/600e-6:.2f} A (TPS62162: about 1.1 A)")
for i in (0.376, 0.521):
    print(f"  dropout at {i:.3f} A, RDS(on) high side 250 mohm typ x 1.6 (hot, estimate) + DCR 82 mohm: VIN >= {3.192 + i*(0.25*1.6+0.082):.2f} V")

# ---------------------------------------------------------------------------
h("14. Coordinator item: speaker fault and the 1.5 A claim")
print("  PUI AS06608PS-R rev D: 4 W rated, 5 W max, 8 ohm +-15 % (6.8 ohm min). Coil DC resistance is NOT on the sheet;")
print("  0.8 x 6.8 = 5.44 ohm is the digital reviewer's assumption, used here too.")
print("  Fault mechanisms: full-scale low-frequency square wave (gain 12 dB clips to the rail); 'large DC output voltage'")
print("  when LRCLK stops while BCLK runs (MAX98357A rev 16 p.16); amplifier output-stage failure.")
def fault(v, rs, dcr):
    i = v / (dcr + rs)
    return i, i * i * dcr, i * i * rs
print(f"  {'5V0':>5} {'series R':>9} {'DCR':>6} | {'I fault':>8} {'P speaker':>10} {'P resistor':>10} | {'buck':>6} {'backlight':>9} {'TOTAL':>6}")
for v in (5.0, 5.5, 5.9):
    for rs in (0.0, 2.2):
        for dcr in (5.44, 6.8):
            i, ps, pr = fault(v, rs, dcr)
            bk = buck_in(i_bound, v)
            b = bl(v)
            print(f"  {v:5.1f} {rs:9.1f} {dcr:6.2f} | {i:6.2f} A {ps:8.2f} W {pr:8.2f} W | {bk:6.3f} {b:9.3f} {bk+b+i:6.2f} A")
print(f"  With a series resistor R the speaker power can never exceed V^2/(4R), whatever the coil resistance:")
for rs in (1.5, 1.8, 2.2, 2.7):
    print(f"    R = {rs} ohm: at 5.9 V max {5.9**2/(4*rs):.2f} W, at 5.5 V {5.5**2/(4*rs):.2f} W; loudness cost at 8 ohm {20*math.log10(8/(8+rs)):.1f} dB, at 6.8 ohm {20*math.log10(6.8/(6.8+rs)):.1f} dB")
print("  Shorted speaker lead with the 2.2 ohm resistor fitted (the amplifier's 2.8 A typ limit no longer trips):")
print(f"    full-scale sine 3.18 V rms: {3.18**2/2.2:.1f} W in the resistor while the announcement plays; DC/square fault at 5 V: {5.0**2/2.2:.1f} W,")
print(f"    current {5.0/2.2:.2f} A = at the eFuse limit (1.79-2.20 A). The resistor must be a flameproof, fusible type.")
print("  Gain strap 6 dB instead (GAIN_SLOT to VDD, no part): full-scale data gives 0 dBFS + 2.1 + 6 (+0.6 tol) dBV")
vpk = 10 ** ((2.1 + 6.6) / 20) * math.sqrt(2)
print(f"    = {vpk:.2f} V peak; square-wave fault {vpk**2/5.44:.2f} W in a 5.44 ohm coil; loudness cost vs 4.5 V peak {20*math.log10(10**(8.1/20)*math.sqrt(2)/4.5):.1f} dB.")
print("    It does NOT bound the LRCLK-loss DC output or an amplifier failure.")
print("  Lower eFuse limit: the fault current (0.9-1.1 A) is below the normal audio peak (1.35 A total), so no setting separates them.")

# ---------------------------------------------------------------------------
h("15. Backlight ballast against the real 5V0 ceiling (5.9 V)")
for r in (130.0, 137.0, 140.0, 150.0):
    print(f"  4 x {r:.0f} ohm 1 %: {bl(5.9, 2.6, r*0.99)*1e3:.1f} mA at 5.9 V (limit 100 mA); {bl(5.0, 3.0, r)*1e3:.1f} mA nominal at 5.0 V, Vf 3.0 V")
