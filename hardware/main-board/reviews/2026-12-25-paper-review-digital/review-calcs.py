#!/usr/bin/env python3
"""Calculations for the digital / display / audio / keypad paper review, 25 Dec 2026.

Run:  python3 review-calcs.py > review-calcs-output.txt
Every input is a datasheet figure named in README.md, or is marked ASSUMED.
"""

def hdr(t):
    print("\n" + "=" * 78 + "\n" + t + "\n" + "=" * 78)

# ---------------------------------------------------------------- rails
V33_MIN_BUCK, V33_MAX_BUCK = 3.18, 3.43      # report 5.4: TPS62162 -3.5 % / +4 %
V33_SUP_TRIP_MIN = 2.871                     # report 5.5: TLV809EA29 falling threshold min
V5_MIN, V5_NOM, V5_USB_MAX, V5_CLAMP = 4.0, 5.0, 5.5, 5.7

# ---------------------------------------------------------------- 1 backlight
hdr("1. Backlight: 8 LEDs, 2 in parallel per cathode pin, one ballast resistor per cathode")
print("Newhaven rev 11: VLED 2.8 / 3.1 / 3.4 V at ILED = 160 mA total (40 mA per cathode, 20 mA per LED).")
print("No maximum current is stated. Vf below 2.8 V at low current / high temperature is ASSUMED.")
print("AO3400A drop ignored (<= 48 mOhm x 0.1 A = 5 mV).\n")
print(f"{'R ohm':>6} {'rail V':>7} {'Vf V':>5} {'mA/cathode':>11} {'mA total':>9} {'% of 160':>9} {'mW in R':>8} {'cd/m2 typ':>10} {'cd/m2 min':>10}")
for R in (130, 110, 100, 91, 82, 68):
    for rail, vf, tag in ((V5_CLAMP, 2.0, "floor"), (V5_CLAMP, 2.4, ""), (V5_CLAMP, 2.6, ""), (V5_CLAMP, 2.8, ""),
                          (V5_USB_MAX, 2.8, ""), (V5_NOM, 3.1, "nominal"), (4.75, 3.4, ""), (V5_MIN, 3.4, "dimmest")):
        i = (rail - vf) / R
        tot = 4 * i
        print(f"{R:>6} {rail:>7.2f} {vf:>5.1f} {i*1e3:>11.1f} {tot*1e3:>9.1f} {tot/0.160*100:>8.0f}% {i*i*R*1e3:>8.0f} {1000*tot/0.160:>10.0f} {800*tot/0.160:>10.0f}  {tag}")
    print()
print("Worst case if one LED of a pair fails open: the other LED carries the whole cathode current.")
for R in (130, 91, 68):
    i = (V5_CLAMP - 2.4) / R
    print(f"  R = {R} ohm: {i*1e3:.1f} mA in one LED = {i/0.020*100:.0f} % of the 20 mA per-LED figure")

# ---------------------------------------------------------------- 2 gate drive
hdr("2. Backlight MOSFET gate drive (AO3400A: Qg 7 nC max at 4.5 V, Qgd 1.8 nC typ, VGS(th) 0.65-1.45 V)")
QG, QGD = 7e-9, 1.8e-9
for rg in (0, 470, 1000):
    if rg == 0:
        print("  no gate resistor: edge set by the GPIO (20 mA default strength, typ): Qg/I =", f"{QG/0.020*1e9:.0f} ns")
        continue
    i_plateau = (V33_MIN_BUCK * 0.8 - 1.45) / rg       # worst: VOH min, Vth max as plateau estimate
    t_edge = QGD / i_plateau
    for f in (1e3, 20e3):
        p_sw = 0.5 * V5_CLAMP * 0.102 * t_edge * 2 * f
        print(f"  Rg = {rg} ohm: Miller time ~ {t_edge*1e6:.2f} us, PWM {f/1e3:.0f} kHz: edge = {t_edge*f*100:.2f} % of period, switching loss ~ {p_sw*1e3:.2f} mW")
print(f"  gate held off in reset: IGSS 100 nA max x 100 kohm = {100e-9*100e3*1e3:.0f} mV (threshold min 650 mV)")
print(f"  gate leakage from a 50 nA GPIO: {50e-9*100e3*1e3:.0f} mV")

# ---------------------------------------------------------------- 3 speaker fault
hdr("3. Speaker power in the amplifier DC / full-scale square-wave fault")
print("P = V^2 / R. Amplifier and wiring resistance ignored (no guaranteed figure), so this is an upper bound.")
print("PUI gives impedance 8 ohm +/-15 % and no DC resistance. Re = k x Z is ASSUMED, k = 0.8 to 1.0.")
print("PUI: rated input 4 W = continuous; max input 5 W = instantaneous peaks.\n")
print(f"{'V':>5} {'Z ohm':>6} {'k':>5} {'Re ohm':>7} {'P W':>6} {'I A':>6}  verdict against 4 W rated / 5 W max")
for v in (V5_NOM, V5_USB_MAX, V5_CLAMP):
    for z in (8.0, 6.8):
        for k in (1.0, 0.9, 0.85, 0.8):
            re_ = z * k
            p = v * v / re_
            verdict = ("above 5 W max" if p > 5 else "above 4 W rated" if p > 4 else "within 4 W rated")
            print(f"{v:>5.1f} {z:>6.1f} {k:>5.2f} {re_:>7.2f} {p:>6.2f} {v/re_:>6.2f}  {verdict}")
print()
print("With a series resistor Rs in the speaker line (fault at 5.7 V, worst Re = 0.8 x 6.8 = 5.44 ohm):")
print(f"{'Rs ohm':>7} {'P spk W':>8} {'% of 4 W':>9} {'P in Rs W':>10} {'I A':>6} {'loss dB @8 ohm':>15} {'loss dB @6.8':>13}")
import math
for rs in (0.0, 1.0, 1.5, 2.2, 2.7, 3.3):
    re_ = 5.44
    i = V5_CLAMP / (re_ + rs)
    p_spk = i * i * re_
    p_rs = i * i * rs
    loss8 = 20 * math.log10(8.0 / (8.0 + rs))
    loss68 = 20 * math.log10(6.8 / (6.8 + rs))
    print(f"{rs:>7.1f} {p_spk:>8.2f} {p_spk/4*100:>8.0f}% {p_rs:>10.2f} {i:>6.2f} {loss8:>15.1f} {loss68:>13.1f}")
print()
print("VBUS total in the fault, by the report's own method (5.6: buck 0.37 A + backlight 0.123 A + amplifier P / V / 0.9):")
for rs in (0.0, 2.2):
    for v, re_ in ((5.5, 6.8), (5.5, 5.44), (5.7, 6.8), (5.7, 5.44)):
        p_tot = v * v / (re_ + rs)
        i_amp = p_tot / v / 0.9
        i_dc = v / (re_ + rs)
        print(f"  Rs {rs:.1f} ohm, {v:.1f} V, Re {re_:.2f} ohm: amplifier {i_amp:.2f} A (pure DC, no switching loss: {i_dc:.2f} A); VBUS total {0.37+0.123+i_amp:.2f} A (DC: {0.37+0.123+i_dc:.2f} A); limit 1.50 A")
print()
print("Same, but if Re is as high as 9.2 ohm (8 +15 %) the resistor sees less; resistor worst case is the low-Re case above.")
print("Digital full-scale ceiling by gain (0 dBFS -> 2.1 dBV + gain, datasheet output-level equation; rail clips at VDD):")
for gain_nom, tol in ((12, 0.6), (9, 0.6), (6, 0.6)):
    vrms = 10 ** ((2.1 + gain_nom + tol) / 20)
    vpk = vrms * math.sqrt(2)
    vpk_clip = min(vpk, V5_CLAMP)
    print(f"  gain {gain_nom} dB (+{tol}): full-scale sine {vrms:.2f} Vrms = {vpk:.2f} V peak; square wave at that peak into 5.44 ohm = {vpk_clip**2/5.44:.2f} W")

# ---------------------------------------------------------------- 4 SD_MODE
hdr("4. MAX98357A SD_MODE level through 2.2 kohm (B2 max 1.5 V selects left; B0 min 0.08 V is shutdown)")
for vdd in (V33_SUP_TRIP_MIN, V33_MIN_BUCK, V33_MAX_BUCK):
    for rpd in (92e3, 108e3):
        for rs in (2.2e3 * 0.95, 2.2e3 * 1.05):
            voh = 0.8 * vdd
            v = voh * rpd / (rpd + rs)
            print(f"  VDD {vdd:.3f} V, VOH {voh:.2f} V, RPD {rpd/1e3:.0f} k, Rs {rs:.0f}: SD_MODE = {v:.2f} V (margin over 1.5 V: {v-1.5:.2f} V)")
print(f"  in reset: GPIO leakage 50 nA x 108 kohm = {50e-9*108e3*1e3:.1f} mV; shutdown needs < 80 mV")
print(f"  board leakage that would lift SD_MODE to 80 mV: {0.08/108e3*1e6:.2f} uA, i.e. below {5.7/ (0.08/108e3) /1e6:.1f} Mohm to the 5 V rail")
print(f"  current into SD_MODE if 3.3 V is present and amp VDD = 0: (3.43-0.3)/2.2k = {(3.43-0.3)/2.2e3*1e3:.2f} mA (abs max 20 mA)")

# ---------------------------------------------------------------- 5 keypad
hdr("5. Keypad: 2.7 kohm 1 % column pull-ups, series resistors, row driver")
for vdd, tag in ((V33_SUP_TRIP_MIN, "at supervisor trip"), (V33_MIN_BUCK, "buck min"), (3.30, "3.30"), (V33_MAX_BUCK, "buck max")):
    imin, imax = vdd / 2727.0, vdd / 2673.0
    print(f"  VDD {vdd:.3f} V ({tag}): contact current {imin*1e3:.3f} to {imax*1e3:.3f} mA per pressed key")
print()
print("Row line voltage seen by the column input when the row GPIO sinks through Rs (GPIO on-resistance ASSUMED 35 ohm, typ-based):")
print(f"{'Rs':>5} {'keys in row':>12} {'V at column pin':>16} {'VIL max (0.25 VDD)':>19} {'margin V':>9}")
for rs in (0, 47, 100):
    for n in (1, 2, 4):
        vdd = V33_MAX_BUCK
        # n pull-ups in parallel feed one row through Rs + Ron
        rp = 2673.0 / n
        v = vdd * (rs + 35.0) / (rp + rs + 35.0)
        vil = 0.25 * vdd
        print(f"{rs:>5} {n:>12} {v:>16.3f} {vil:>19.3f} {vil-v:>9.3f}")
print()
print("Two keys on one column in two rows, idle row driven HIGH by mistake (push-pull): current through both contacts")
for rs in (0, 47, 100):
    i = V33_MAX_BUCK / (2 * rs + 35.0 + 60.0)     # sink ~35 ohm, source ~60 ohm ASSUMED from 28 mA / 40 mA typ at drive 3 scaled to drive 2
    print(f"  Rs = {rs:>3} ohm per line: ~{i*1e3:.0f} mA (switch rating 50 mA max)")
print("  With idle rows left high-impedance (open-drain), this current is zero.")
print()
print("ESD residual into the ESP32 pin behind a TPD4E05U06 (clamp 14 V typ at 5 A, RDYN 0.8 ohm typ; IEC 8 kV contact: 30 A first peak, 16 A at 30 ns):")
for ipk in (16.0, 30.0):
    vcl = 14.0 + 0.8 * (ipk - 5.0)
    for rs in (0, 22, 47, 100):
        if rs == 0:
            print(f"  I = {ipk:.0f} A: TVS ~{vcl:.0f} V; with no series resistor the pin's own diode (about VDD + 0.7 V) conducts before the TVS (VBR 6.5 V min)")
        else:
            print(f"  I = {ipk:.0f} A: TVS ~{vcl:.0f} V; Rs = {rs} ohm limits the pin current to ~{(vcl-4.1)/rs*1e3:.0f} mA")
print("  For scale: 2 kV HBM (the ESP32 pin rating) is a 1.33 A peak through 1.5 kohm.")

# ---------------------------------------------------------------- 6 CC sense
hdr("6. CC sense on ADC1: Espressif start-up rule (ADC GPIO <= 1.4 V or >= 2.0 V for 5 ms after CHIP_PU)")
bands = (("vRd-USB (default)", 0.25, 0.61), ("vRd-1.5", 0.70, 1.16), ("vRd-3.0", 1.31, 2.04))
print("Direct connection (the report):")
for name, lo, hi in bands:
    bad = not (hi <= 1.4 or lo >= 2.0)
    print(f"  {name:<18} {lo:.2f} to {hi:.2f} V  -> {'INSIDE the forbidden 1.4-2.0 V band for part or all of the range' if bad else 'allowed'}")
print("  nominal 3 A source: 330 uA x 5.1 k = %.2f V" % (330e-6 * 5100))
print()
print("Fix: CC --100k--+-- GPIO, 100k to GND, 100 nF to GND (Rd 5.1 k 1 % stays on CC):")
rt, rb = 100e3, 100e3
ratio_nom = rb / (rt + rb)
ratio_lo = rb * 0.99 / (rt * 1.01 + rb * 0.99)
ratio_hi = rb * 1.01 / (rt * 0.99 + rb * 1.01)
for name, lo, hi in bands:
    print(f"  {name:<18} tap {lo*ratio_lo:.3f} to {hi*ratio_hi:.3f} V")
t1, t2 = 0.66 * ratio_nom, 1.23 * ratio_nom
print(f"  thresholds at the tap: {t1:.3f} V and {t2:.3f} V (Type-C 0.66 V and 1.23 V halved)")
print(f"  gap default/1.5 A at tap: {0.61*ratio_hi:.3f} to {0.70*ratio_lo:.3f} V; gap 1.5 A/3 A: {1.16*ratio_hi:.3f} to {1.31*ratio_lo:.3f} V")
print(f"  ADC ATTEN1 (0-1100 mV) error +/-6 mV; pin leakage 50 nA x 50 kohm = {50e-9*50e3*1e3:.1f} mV; divider ratio error +/-{(ratio_hi/ratio_nom-1)*100:.1f} %")
print(f"  smallest margin threshold-to-band: {min(t1-0.61*ratio_hi, 0.70*ratio_lo-t1, t2-1.16*ratio_hi, 1.31*ratio_lo-t2)*1e3:.0f} mV")
c1, c2 = (0.61*ratio_hi + 0.70*ratio_lo) / 2, (1.16*ratio_hi + 1.31*ratio_lo) / 2
print(f"  thresholds centred in the gaps instead: {c1:.3f} V and {c2:.3f} V; smallest margin {min(c1-0.61*ratio_hi, c2-1.16*ratio_hi)*1e3:.0f} mV")
print(f"  current into an unpowered pin through 100 kohm at CC = 2.04 V: {2.04/100e3*1e6:.0f} uA")
print(f"  highest tap voltage {2.04*ratio_hi:.3f} V <= 1.4 V: start-up rule met for every source")
rd_eff = 1 / (1 / 5100 + 1 / (rt + rb))
rd_eff_clamped = 1 / (1 / 5100 + 1 / rt)
print(f"  effective Rd: {rd_eff:.0f} ohm ({(rd_eff/5100-1)*100:+.1f} %), and {rd_eff_clamped:.0f} ohm ({(rd_eff_clamped/5100-1)*100:+.1f} %) if an unpowered pin clamps the tap to 0 V; Type-C allows 5.1 k +/-10 %")
print(f"  filter time constant: 50 kohm x 100 nF = {50e3*100e-9*1e3:.0f} ms")
print()
print("Unpowered module with CC wired straight to the pin (the report), 3 A source, pin clamped by its diode to the dead 3.3 V rail:")
for vclamp in (0.3, 0.5, 0.7):
    print(f"  pin clamp {vclamp:.1f} V -> CC = {vclamp:.1f} V; a 3 A source reads below 0.80 V as Ra (cable), not Rd (sink): {'NOT seen as a sink' if vclamp < 0.8 else 'ok'}")

# ---------------------------------------------------------------- 7 panel logic
hdr("7. Panel logic levels and the 3.3 V rail window")
print("ESP32 VOH >= 0.8 VDD, VOL <= 0.1 VDD (no load); panel VIH >= 0.7 VDDI, VIL <= 0.3 VDDI.")
for vddi in (V33_MIN_BUCK, 3.30, V33_MAX_BUCK):
    print(f"  VDDI = VDD = {vddi:.2f} V: VOH {0.8*vddi:.2f} >= VIH {0.7*vddi:.2f} (margin {0.1*vddi:.2f} V); VOL {0.1*vddi:.2f} <= VIL {0.3*vddi:.2f}")
print("  VDDI = 1.8 V with a 3.3 V MCU: MCU high 2.54-3.43 V against panel input abs max VDDI + 0.5 = 2.30 V -> not allowed")
print(f"  rail max {V33_MAX_BUCK} V against panel IOVDD max 3.30 V: over by {V33_MAX_BUCK-3.30:.2f} V")
print(f"  rail max {V33_MAX_BUCK} V against ESP32 eFuse-write limit 3.30 V: over by {V33_MAX_BUCK-3.30:.2f} V")
print("  window that meets both and the supervisor (release <= 3.034 V): 3.034 V < rail <= 3.300 V")
for tol in (0.04, 0.03, 0.02, 0.015):
    lo_nom = 3.034 / (1 - tol)
    hi_nom = 3.300 / (1 + tol)
    ok = hi_nom >= lo_nom
    print(f"    regulator total tolerance +/-{tol*100:.1f} %: nominal must be {lo_nom:.3f} to {hi_nom:.3f} V {'-> possible' if ok else '-> impossible'}")
print("  IM1 / IM2 strap through one shared resistor Rs to VDDI, against the panel's 10 kohm pull-downs (two in parallel = 5 kohm):")
for rs in (0, 470, 1000):
    print(f"    Rs = {rs} ohm: level = {5000/(5000+rs):.3f} x VDDI (needs >= 0.7); current if a Rev1A panel (pin 33 = GND) is fitted: {'short on the rail' if rs==0 else f'{V33_MAX_BUCK/rs*1e3:.1f} mA'}")

# ---------------------------------------------------------------- 8 SPI / I2S
hdr("8. Clock checks")
print(f"  ST7789VI write cycle 16 ns min -> {1e3/16:.1f} MHz max; read cycle 150 ns min -> {1e3/150:.2f} MHz max")
for f in (20e6, 40e6):
    print(f"  full frame 240x320x16 bit at {f/1e6:.0f} MHz: {240*320*16/f*1e3:.0f} ms")
print(f"  I2S at 16 kHz: BCLK = 32 x LRCLK = {32*16} kHz, 64 x = {64*16} kHz; allowed 243.2 kHz to 25.804 MHz; 256 kHz (8 kHz x 32) is the special case, not used")
print(f"  LRCLK range 2: 15.2 to 16.8 kHz -> 16 kHz needs +/-5 % or better")

# ---------------------------------------------------------------- 9 backlight life
hdr("9. Backlight life (20 000 h min to half brightness at 160 mA, 25 C)")
for hpd in (12, 24):
    print(f"  {hpd} h/day: {20000/(hpd*365):.1f} years at the rated point (longer at lower current, shorter when hot)")
