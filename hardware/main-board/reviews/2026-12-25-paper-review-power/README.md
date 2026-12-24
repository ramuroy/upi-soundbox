# Paper review: power and USB-C section of the main board

Date: 25 Dec 2026. Reviewer: independent hardware review agent. Nothing was built or measured; this is a paper check.

Reviewed: `docs/research/hardware-components.md` sections 2.5, 3.1, 5.1–5.7, 6, 7.4, 7.5 and the section 8 BOM lines for
these blocks; `docs/decisions.md` UP-007 to UP-017; `docs/research/passives-selection.md` section 3 and 4 (capacitor and
resistor choices); three findings handed over from the digital review (`../2026-12-25-paper-review-digital/README.md`).

## 1. Result in one page

The power chain as drawn will not pass. One blocker, four major findings, sixteen minor ones.

| # | Severity | Finding | Fix |
|---|---|---|---|
| B1 | BLOCKER | CC1/CC2 wired straight to ADC pins GPIO1/2. With a 3 A charger CC sits at 1.53–1.93 V, inside the 1.4–2.0 V band Espressif forbids on ADC pins during chip start-up. The pins are also unprotected and can load CC when the chip is unpowered | Keep Rd 5.1 kΩ on each CC. Add per CC pin 100 kΩ series, 100 kΩ to ground, 100 nF at the GPIO. Read with ADC attenuation 1 |
| M1 | MAJOR | 3.3 V rail can reach 3.43 V. Two limits are 3.30 V: eFuse writing on the ESP32-S3, and the panel's IOVDD | Replace TPS62162DSGR with TPS629210DRLR, feedback 43.2 kΩ / 10.0 kΩ 0.1 %, forced PWM: 3.152–3.225 V |
| M2 | MAJOR | The "survives a 9–18 V adapter" claim is not proven. Hot-plug ringing was checked for 5.5 V only. A live 12 V source rings C1 to 22–25 V against the eFuse's 20 V absolute maximum | Put 1 Ω in series with C1, add 0.1 µF at the IN pin, add a 12 V TVS (SMAJ12A). State the survivable range as "up to 12 V". A 20 V range needs a 28 V eFuse (out of stock in India today) |
| M3 | MAJOR | Speaker and the 1.5 A claim in the amplifier fault: up to 6.4 W in a 4 W speaker and 1.54 A from VBUS | One 2.2 Ω flameproof fusible resistor in series with the speaker (agree with the digital review), with two conditions (section 4) |
| M4 | MAJOR | Running from a 500 mA source (UP-008) is not shown to work. About 155 mA is left for backlight and sound during a Wi-Fi transmit burst, and that figure rests on a typical current | Firmware limits listed in section 4; state on paper that 500 mA operation is "best effort", not guaranteed |

Minor findings m1–m16 are in section 5. Verdicts on every item the coordinator sent are in section 6.

Stock read at DigiKey India on 25 Dec 2026 (public pages, no login):

| Part | In stock | Note |
|---|---|---|
| TPS629210DRLR (proposed buck) | 11 303 | Active. ₹174.02 at 1, ₹103.51 at 100 |
| TPS259531DSGR (eFuse in the design) | **13** | Active. Only 13 pieces: check other distributors before the schematic |
| TPS259470ARPWR (28 V eFuse, option for M2) | **0** | 3 000 expected 08 Jul 2027. TPS259474ARPWR also 0 |
| TVS2200DRVR | 206 | Only needed with the 28 V eFuse option |

## 2. How the check was done

- Every number was read again from the manufacturer's datasheet. Only minimum and maximum limits are used as limits.
  A typical value is marked **typ**.
- Datasheets are cited from the repo library `hardware/main-board/datasheets/` (file name, revision, page). My own fresh
  downloads of eleven of them are byte-identical to the repo copies (SHA-256 compared), so the repo copies are current.
- Documents that are not in the library yet were downloaded to a scratch folder and are listed in section 9 with their
  checksums. Any part taken from them into the design needs its datasheet added to the library first.
- Calculations: `power-review-calc.py` (Python 3.15.3, standard library, run on ramus-fedora).
  Output: `power-review-calc-output.txt`. Earlier runs are kept beside it (`…-run1-failed.txt` to
  `…-run5-superseded.txt`). "calc §N" below points to a section of that output.

Short names used for the datasheets:

| Short name | Repo file | Revision |
|---|---|---|
| TPS2595 | `ti-TPS2595-SLVSE57C.pdf` | SLVSE57C, April 2018 |
| TPS6216x | `ti-TPS6216x-SLVSAM2E.pdf` | SLVSAM2E |
| TLV809E | `ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf` | SLVSES2J |
| TPD4E05U06 | `ti-TPDxE05U06-SLVSBO7O.pdf` | SLVSBO7O |
| S3 DS | `espressif-ESP32-S3-v2.2.pdf` | v2.2 |
| Module DS | `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` | v1.8 |
| HDG | `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf` | master, 14 Dec 2026 |
| MAX | `adi-MAX98357A-MAX98357B-rev16.pdf` | 19-6779 Rev 16 |
| NHD | `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` | Rev 11 |
| Murata L | `murata-DFE252012F-spec-JETE243A-0017D-01.pdf` | JETE243A-0017D-01 |
| PUI | `pui-AS06608PS-R-revD.pdf` | Rev D |
| Type-C | scratch copy, USB Type-C Specification Release 2.0, August 2019 | see section 9 |

## 3. Blocker

### B1. CC sensing wired straight to GPIO1 and GPIO2

Report section 5.2: 5.1 kΩ on each CC pin and "straight to ADC1_CH0/1".

**What is wrong**

1. **Espressif's start-up rule is broken by the recommended charger.** HDG p.21: "ensure that the voltage on the ADC
   GPIOs stays at or below 1.4 V or above 2.0 V for the first 5 ms after the CHIP_PU voltage rises to 0.75 × VDD during
   every chip startup". HDG p.12 says a breach may affect chip start-up.
   - CC is powered before VBUS and stays up through every reset, so the pin is at the CC voltage at every start.
   - With Rd 5.1 kΩ 1 % the CC voltage is (calc §8 A):

   | Source | CC voltage | Start-up rule |
   |---|---|---|
   | Default USB, 56 kΩ or 80 µA | 0.32–0.57 V | ok |
   | 1.5 A, 22 kΩ or 180 µA | 0.84–1.09 V | ok |
   | 3.0 A, 10 kΩ or 330 µA | **1.53–1.93 V** | **inside 1.4–2.0 V** |

   The 3 A adapter is the one the product recommends (UP-008).
2. **ADC accuracy is not valid as wired.** Espressif's accuracy figures need a 100 nF capacitor at the pin (S3 DS §5.5
   p.66; HDG p.21). 100 nF cannot sit directly on CC.
3. **No protection.** The pin's input limit is VDD + 0.3 V (S3 DS Table 5-4 p.65). CC is next to VBUS in the receptacle
   (`gct-USB4105-drawing-revB4.pdf`, pins A4/A5 and B4/B5). A VBUS-to-CC short puts 5.5 V on a GPIO. The TPD4E05U06
   does not help: it starts to conduct at 6.5 V minimum (TPD4E05U06 p.6).
4. **Unpowered behaviour is not specified.** Before VBUS exists the ESP32 has no supply. Espressif does not state that
   GPIOs are high-impedance without supply. If the pin clamps CC towards the dead 3.3 V rail, a 3 A source may read
   less than 0.85 V, which it must treat as "no sink" (Type-C Table 4-34 p.241), and never turn VBUS on. This cannot be
   shown safe or unsafe on paper, which is itself the problem.
5. **Firmware fault.** A pin driven high pulls CC above the source's "open" level; the source then removes VBUS
   (Type-C p.178).

**Options compared** (calc §11)

| | Split Rd 2.7 k + 2.7 k, tap to ADC | Split Rd 1.8 k over 3.3 k | **Rd 5.1 k whole + 100 k / 100 k + 100 nF** |
|---|---|---|---|
| Rd seen by the source | 5.40 kΩ (+4.8 to +6.9 %) | 5.10 kΩ (±1 %) | 4.97 kΩ (−3.5 to −1.5 %) |
| Limit (Type-C Table 4-25 p.236) | ±10 % | ±10 % | ±10 % |
| Pin voltage with a 3 A source | 0.66–1.03 V | 0.85–1.33 V | 0.66–1.03 V |
| Rd if the pin clamps to 0 V at attach | 2.7 kΩ (−47 %): default, 1.5 A and 3 A sources all read "no sink" | 1.8 kΩ (−65 %): same | 4.85 kΩ (−5 %): all sources still see a sink |
| Pin driven high by a firmware fault | CC 3.4–3.7 V: source detaches, power lost | same | CC 0.55–1.74 V: stays attached |
| Current into the pin if CC is shorted to 20 V | 4.7 mA | 8.0 mA | 0.13 mA |
| Parts per CC pin | 2 R + 1 C | 2 R + 1 C | 3 R + 1 C |

- The "clamps to 0 V" row is the hard worst case. A real clamp is a diode above a dead rail, so the split-Rd options
  would probably work. "Probably" is not enough for the part that decides whether the product powers up at all.
- Comparators in place of the ADC: one dual comparator plus a reference divider, at least four more parts, no gain.
- Dropping the 1.5 A / 3 A distinction: sensible in firmware (see below), but it saves no hardware. CC still reaches
  2.04 V with a 3 A source, so the divider is still needed.

**Fix (chosen): Rd stays 5.1 kΩ 1 % on each CC pin. Per CC pin add 100 kΩ from CC to the GPIO, 100 kΩ from the GPIO to
ground, and 100 nF at the GPIO.** This is the same network the digital review proposed. Six added parts in total
(4 × 100 kΩ, 2 × 100 nF; both values are already on the BOM).

Numbers (calc §8 B1):

| Item | Value | Limit |
|---|---|---|
| Rd seen by the source, chip powered | 4.92–5.02 kΩ | 4.59–5.61 kΩ (±10 %) |
| Rd seen by the source, chip unpowered, worst case | 4.80–4.85 kΩ (−5.9 % at worst) | still inside ±10 %; Type-C allows a wider ±20 % Rd while unpowered (p.235–236) |
| CC seen by a 3 A source at its minimum current, worst case | 1.46 V | ≥ 0.85 V |
| CC seen by a default source at its minimum current | 0.307 V | ≥ 0.25 V |
| Pin voltage, any valid source | ≤ 1.03 V | ≤ 1.4 V (start-up rule); ≤ 1.1 V (attenuation 1 range) |
| Pin voltage, CC shorted to VBUS at 5.5 V | 2.75 V | ≤ VDD + 0.3 V |
| Time constant at the pin | 5 ms | Type-C allows the sink 60 ms to follow a change (tSinkAdj) |

Thresholds as seen at the pin (Type-C Table 4-36 p.241, halved):

| Band | At CC | At the pin |
|---|---|---|
| Default USB | 0.25–0.61 V | 125–305 mV |
| 1.5 A | 0.70–1.16 V | 350–580 mV |
| 3.0 A | 1.31–2.04 V | 655–1020 mV |

- Decision level between default and 1.5 A: 328 mV at the pin. Distance to each band: 22.5 mV.
- Error budget: ADC ±6 mV (attenuation 1; Espressif gives this at 25 °C only) + resistor ratio 3.3 mV + leakage 2.5 mV
  = 11.8 mV. Margin 10.7 mV. Espressif gives no figure over temperature, so firmware must treat a reading within
  15 mV of the level as the lower advertisement.
- Effect of the 100 nF: none on CC. It sits behind 100 kΩ, so the source sees only Rd and the line. Detection timing at
  the source (100–200 ms debounce) is unchanged.
- Firmware rules that go with it: wait 30 ms after start before the first reading (GPIO1/2 put out a 60 µs low glitch at
  power-up, HDG Table 10 p.20, which empties the 100 nF); never enable a pull-up, pull-down or output on GPIO1/2; use
  one decision only, "default" or "1.5 A and above". The product never needs more than 1.5 A (section 4, M4).
- 47 kΩ / 47 kΩ with Rd 5.36 kΩ also works and gives 1.2 mV more margin (calc §8 B2). It needs a new resistor value.
  Not preferred.

## 4. Major findings

### M1. The 3.3 V rail can exceed 3.30 V

- TPS62162 output accuracy: −3 % / +3 % in PWM, −3.5 % / +4 % in power-save mode (TPS6216x p.6). Range 3.184–3.432 V.
- S3 DS Table 5-2 note 3, p.64: "If writing to eFuses, the voltage on VDD3P3_CPU should not exceed 3.3 V". This product
  writes eFuses at provisioning and in the field.
- NHD p.7: IOVDD 1.65 V min, 1.8 V typ, **3.3 V max**. NHD's revision table (p.3, revision 6, 09/05/2023) says the
  "VDD/IOVDD Supply Voltage Range" was updated on purpose, so this is not a stale number. The controller's own sheet
  (`sitronix-ST7789VI-V1.6.pdf` p.14, p.38) allows VDDI up to 3.6 V, but Newhaven's limit governs the module.
- Lower edge of the window: the supervisor releases reset at up to 3.034 V (TLV809E p.8: 2.93 V +2 %, hysteresis up to
  1.5 %). So the rail must stay inside **3.034–3.300 V**. The TPS62162 cannot: its total band is 7.5 % wide and the
  window is 8.4 % wide with no room for ripple, load steps or resistor tolerance, and it has no 3.2 V version.

**Fix: TPS629210DRLR (TI, SOT-583, 8 pins, leaded), external feedback, forced PWM.** Datasheet SLVSGE0B (scratch copy,
section 9; must go into the library).

| Item | Value | Source |
|---|---|---|
| Input range | 3–17 V, absolute maximum 18 V | p.4. Covers the eFuse ceiling of 5.9 V with 3 × margin |
| Feedback voltage | 0.6 V, −1.1 % / +0.75 % over 3–17 V in and −40 to 125 °C | p.5–6 |
| Feedback pin leakage | 100 nA max | p.6 |
| R1 (VOUT to FB) | **43.2 kΩ 0.1 %**, 25 ppm/°C or better | |
| R2 (FB to GND) | **10.0 kΩ 0.1 %**, 25 ppm/°C or better | TI: lower values give the best accuracy (p.20) |
| Nominal output | 3.192 V | |
| DC range, all tolerances | **3.152–3.225 V** | calc §13 |
| Margin to 3.300 V | 75 mV | |
| Margin to reset release (3.034 V) / reset (2.989 V) | 118 mV / 163 mV | |
| MODE/S-CONF | tied to VIN: external feedback, 2.5 MHz, forced PWM, output discharge on | Table 8-1 p.11, level 2 |
| EN | tied to VIN (pin rated 18 V) | p.3–4 |
| VOS | to the positive pad of the output capacitor | p.3 |
| High-side current limit | 1.5–2.1 A, guaranteed over temperature | p.5 |
| Soft start | 600 µs typ, 700 µs max | p.6 |

- Why 0.1 % resistors: with 1 % parts the range is 3.106–3.273 V, only 27 mV below 3.30 V.
- Why not 432 kΩ / 100 kΩ: the pin leakage alone adds up to 43 mV.
- Why forced PWM: it takes power-save ripple and offset out of the stack. The cost is about 5 mA (typ, p.5) of
  quiescent current, which does not matter on USB power.
- Not in the 3.152–3.225 V range: load regulation and load-step droop and overshoot. TI gives only typical curves for
  these. The 75 mV and 163 mV margins are what covers them.
- **Inductor:** stays DFE252012F-2R2M=P2 (2.2 µH is the nominal value for this part too, p.4 and p.21). The margin
  is now on a guaranteed limit: short-circuit peak about 2.27 A against 3.3 A, 1.46 × (calc §13).
- **Capacitors:** stay. The part needs 3 µF effective at the input and 10–100 µF effective at the output (p.4).
  C2 gives 4.71 µF minimum; C3 + C4 + module give about 39–61 µF.
- **Inrush:** the slower soft start cuts the 3.3 V charging current from about 1.1 A to about 0.33 A (calc §13).
- Lower rail, side effect for the digital side to confirm: logic levels with a 3.15–3.23 V rail against the LCD and
  the MAX98357A inputs. Not checked in this review.
- Before adoption: read the whole datasheet (PG pin when unused, layout section, thermal pad-less package heat path)
  and add it to the library. I read the tables cited above, not every page.

Other routes looked at: a written statement from Newhaven would clear the IOVDD half only; the eFuse-write limit
remains. A separate low-drop rail for IOVDD adds parts and does not fix the ESP32. No fixed-3.2 V buck with a 5.9 V
input rating was found.

### M2. Overvoltage and hot-plug: the 9–18 V survival claim is not proven

Report section 5.3 and UP-017: no VBUS TVS, "hot-plug ≤ 2 × 5.5 = 11 V", and the eFuse clamp protects against a
9–18 V adapter.

**What the datasheet says**

- IN absolute maximum 20 V (TPS2595 p.5). The recommended table says the input "should be limited to the clamp
  voltage" in normal use (p.5, note 1).
- TI: a TVS may be needed where input transients can exceed the absolute maximum (p.33–34).
- During a clamp the FET works as a linear regulator. Overvoltage clamping is **not** reported on FLT (Table 2 p.24).
- Thermal shutdown 157 °C **typ**, no minimum. Auto-retry after 93 ms **typ**.

**What the calculation shows**

Hot-plug into a source that is already live (calc §5; ideal step, cable 0.3–2 µH and 30–250 mΩ):

| Source | C1 alone, linear | C1 alone, with its real loss of capacitance | 1 Ω in series with C1 + 0.1 µF at the pin |
|---|---|---|---|
| 5.5 V | 10.1 V | 10.4 V | 6.2 V |
| 9 V | 16.5 V | 17.7 V | 10.2 V |
| 12 V | **21.9 V** | **24.8 V** | 13.6 V |
| 20 V | 36.6 V | 49.9 V | 22.7 V |

- "2 ×" is not an upper bound for a ceramic capacitor: it loses capacitance as the voltage rises, and the peak goes
  above 2 ×. The selected 50 V part keeps this small at 5.5 V (1.88 ×) and the 5.5 V case stays harmless.
- A 12 V source that is live when plugged in exceeds the eFuse's 20 V absolute maximum. The report checked 5.5 V only.
- The model has no contact bounce and uses a fitted capacitance curve. Treat the figures as ±20 %.

Sustained overvoltage (calc §3; 60 °C ambient, RθJA 65.6 °C/W, p.6):

| VBUS | Idle, about 0.2 A | Speaking, about 1.0 A |
|---|---|---|
| 9 V | 0.76 W, 110 °C: runs hot, no warning | 3.8 W: thermal shutdown, restart, repeat |
| 12 V | 1.36 W, 149 °C: over the 125 °C rating | shutdown loop |
| 15–20 V | shutdown loop | shutdown loop |

So "survives" means: the product reboots in a loop for as long as the bad adapter is connected. TI does not rate how
long the part may cycle like that.

**Fix (minimum, keeps the eFuse): three parts**

1. **1 Ω in series with C1** (0805 or larger, pulse-rated thick film). It damps the ringing: 12 V gives 13.6 V, 15 V
   gives about 17 V. TI describes the method in SLUAAL8 (May 2023; TI's example is 2 Ω + 2.2 µF plus 0.1 µF).
2. **0.1 µF directly at the IN pin** (the BOM's 100 V 0603 part). TI asks for 0.001–0.1 µF close to the pin (p.34).
3. **TVS on VBUS at the connector: SMAJ12A** (Vishay sheet, revision 09-Jan-2024, scratch copy): stand-off 12 V,
   breakdown 13.3–14.7 V, clamp 19.9 V at 20.1 A. It does not conduct on any source up to 12 V. It keeps the IN pin
   under 20 V in a surge. On a 15–20 V source it conducts and fails short, which trips the source instead of passing
   20 V into the board. It also gives the ESD diode at the power entrance that Espressif asks for (HDG p.8).
4. Rewrite the claim: "survives any source up to 12 V; restarts in a loop above about 6 V under load; a source above
   13 V sacrifices the TVS".

**If the owner wants real 20 V survival** (a USB-PD charger stuck at 20 V): that needs a 28 V eFuse with a cut-off
instead of a clamp. Candidate TPS259470ARPW (SLVSFC9C: IN absolute maximum 28 V p.7, OVLO threshold 1.183–1.223 V
p.9, reverse blocking, pull-ups to VIN must be 350 kΩ or more p.7) with a TVS2200. It is **out of stock at DigiKey
India until July 2027**, and I have not checked it pin by pin. Not recommended now.

### M3. Speaker in the amplifier fault, and the 1.5 A claim

Handed over from the digital review (its finding B2). I agree with the finding and with its fix, with two conditions.

- Three ways to get full voltage on the speaker: a full-scale low-frequency square wave (gain is strapped to 12 dB, so
  full-scale data clips to the rail); "a large DC output voltage" if LRCLK stops while BCLK runs (MAX p.16, the
  datasheet's own words); a failed output stage. The amplifier's DC blocker (3.7 Hz, MAX p.16) does not stop the first
  two.
- The 5 V rail ceiling is 5.9 V, not 5.7 V (finding m1). Coil DC resistance is not on PUI's sheet; 5.44 Ω (0.8 × 6.8)
  is an assumption.

| 5 V rail | Series resistor | Speaker power (coil 5.44 Ω) | VBUS total in the fault |
|---|---|---|---|
| 5.0 V | none | 4.60 W | 1.41 A |
| 5.5 V | none | 5.56 W | 1.48 A |
| 5.9 V | none | **6.40 W** | **1.54 A** |
| 5.0 V | 2.2 Ω | 2.33 W | 1.15 A |
| 5.9 V | 2.2 Ω | 3.24 W | 1.23 A |

(calc §14. PUI: 4 W rated, 5 W max.)

- With 2.2 Ω the speaker can never get more than V² / 4R = 3.96 W at 5.9 V, **whatever the coil resistance is**. That
  removes the dependence on the unknown coil resistance. 1.8 Ω would not (4.83 W).
- With the resistor the fault total is 1.05–1.23 A, so "below 1.5 A in every firmware fault" becomes true.
- Cost: 2.1 dB of loudness at 8 Ω (2.4 dB at 6.8 Ω), all the time.

Alternatives checked:

| Alternative | Verdict |
|---|---|
| Lower eFuse limit | Does not work. The fault current (0.9–1.1 A) is below the normal audio peak, so no setting separates them |
| Gain strap 6 dB (GAIN_SLOT to VDD), no part | Bounds the square-wave case to 2.7 W for the same 2 dB. Does **not** bound the LRCLK-loss DC output or an amplifier failure. Not enough alone |
| Hardware interlock on the amplifier supply | More parts than one resistor |
| Speaker rated 6.5 W continuous or more | Valid, no loudness cost, needs a new part search and case |

**Two conditions on the resistor**

1. **It must be a flameproof, fusible type, and sit clear of plastic.** With the resistor fitted, a shorted speaker
   lead no longer trips the amplifier's current limit (2.8 A **typ**, MAX p.28): the resistor becomes the load. A
   full-scale announcement then puts 4.6 W in it, and a fault at 5 V puts 11.4 W in it at 2.27 A, right at the eFuse
   limit, so the eFuse may not trip (calc §14). A fusible resistor opens; an ordinary 2512 chip may burn. No part was
   selected or verified here.
2. Use 5.9 V, not 5.7 V, as the rail ceiling in the note.

### M4. Power budget and the 500 mA source (UP-008)

Section 5.6 says 0.97 A normal, 1.40 A fault, "below 1.5 A in every case".

| Claim | Re-derived | Verdict |
|---|---|---|
| Normal 0.97 A | 1.00 A **average**; **1.35 A at each audio peak** | The amplifier line used average power. A class-D amplifier draws twice the average at the signal peak, and 20 µF cannot smooth audio (calc §9) |
| Fault 1.40 A | 1.41–1.54 A without the series resistor; 1.05–1.23 A with it | See M3 |
| "Below 1.5 A in every case" | True for normal use (1.35 A peak). False for the amplifier fault without M3's fix. False for hardware shorts, which draw up to the eFuse limit of 2.20 A | Reword |
| ESP32 0.5 A | 0.5 A is Espressif's sizing figure for the supply (Module DS Table 6-2 p.27). The largest listed current is 355 mA, transmit 802.11b at 20.5 dBm, a "peak" at 25 °C with no maximum (Table 6-4 p.28) | 0.5 A is the right design bound |

On a 500 mA source, with VBUS 4.4 V at the board (calc §9):

- Wi-Fi transmit burst: 0.345 A from VBUS using the 355 mA figure. 155 mA is left.
- Backlight at full: 49 mA. That leaves 105 mA at the audio peak: 0.20 W average sine, 8.8 dB below full volume.
- With Espressif's 0.5 A sizing figure the buck alone takes 0.478 A. So 500 mA operation **cannot be guaranteed on
  paper**; it rests on a typical current.
- If the source limits hard, the buck draws more current as VBUS falls, VBUS collapses to the eFuse's turn-off level
  and the product restarts. The supervisor makes that restart clean. It does not keep the product running.

**Fix (firmware, no parts):**

- Start with backlight and amplifier off. Read CC first (after 30 ms, B1).
- On "default": backlight at 25 % or less, audio capped about 8 dB down, and no audio while a Wi-Fi burst is expected
  if that can be arranged.
- Count restarts caused by brownout and step the limits down after one.
- Record in UP-008 that 500 mA operation is best effort.
- The real minimum source for full function is 1.5 A.

## 5. Minor findings

| # | Finding | Evidence | Fix |
|---|---|---|---|
| m1 | **The 5 V rail ceiling is 5.9 V, not 5.7 V.** The output follows the input until VOVC, then drops to VCLAMP | TPS2595 p.7: VOVC 5.5–5.9 V; VCLAMP 5.2–5.7 V | Use 5.9 V everywhere. MAX98357A: 0.1 V below its 6 V absolute maximum (MAX p.4), outside its 5.5 V operating range; acceptable for a fault, function not guaranteed. Capacitors: 16 V parts have 2.7 × |
| m2 | Backlight at 5.9 V: 102.6 mA with 130 Ω, over the 100 mA limit the report uses | calc §15 | 4 × 137 Ω 1 %: 97.3 mA at 5.9 V, 58 mA nominal |
| m3 | dVdt pin open. Turn-on slew 21.9 V/ms **typ** only; inrush 0.44–0.49 A typ into the 5 V capacitors | TPS2595 p.8; calc §4, §12 | Add CdVdt 22 nF (minimum allowed 3.3 nF, rating ≥ 4 V, p.5): 1.9 V/ms, 43 mA. One part. It turns a typical-only figure into a designed one |
| m4 | EN divider. With 200 kΩ / 100 kΩ, EN exceeds its 6 V recommended maximum above 17.8 V in | TPS2595 p.5, p.8; calc §10 | 220 kΩ / 100 kΩ as the passives note proposes. See item C2 in section 6 |
| m5 | FLT is unused. A trip, a thermal shutdown or a retry loop leaves no trace | TPS2595 Table 2 p.24 | FLT to a spare GPIO with a 100 kΩ pull-up to 3.3 V. If no GPIO is free, a test point |
| m6 | VOS pin of the buck is not mentioned in the report | TPS6216x p.10, p.26 | VOS to the output capacitor's pad, short, away from SW. FB to AGND (fixed version). Same for the TPS629210 |
| m7 | "ILIMF 1.45–2.45 A guaranteed" is not what TI states | TPS6216x p.6: at VIN 12 V, 25 °C only | Goes away with M1 (TPS629210: 1.5–2.1 A over temperature). If the TPS62162 stayed: drop the word "guaranteed"; peak with the output shorted is 2.55 A, not 2.49 A (calc §6) |
| m8 | Dropout figure uses an estimated switch resistance | TPS6216x p.6: 600 mΩ max only for VIN ≥ 6 V | Mark as estimate. Result still fine: 3.6–3.8 V needed at VBUS, turn-off is at 3.23–3.82 V (calc §6, §10) |
| m9 | Supervisor is push-pull. Nothing else can pull CHIP_PU low (no reset button, no programmer, no test fixture) | TLV809E p.8 (VOH/VOL); report 7.5 "measure only" | If any external reset is ever wanted: TLV803EA29DBZR (open-drain, same pinout, p.26) + 10 kΩ pull-up. Otherwise keep and note it |
| m10 | Fast power loss: the rail can pass the flash's 2.7 V minimum before reset is low. At unplug during a transmit burst the rail falls about 9.5 V/ms; reset takes up to 50 µs | TLV809E p.9; Module DS Table 6-8 p.30; calc §7 | Firmware: power-loss-safe storage only (NVS, journalled writes). No hardware change |
| m11 | Section 5.1 diagram still shows "22 Ω → LED-A" | report 5.1 against 2.5 | Correct the diagram |
| m12 | Murata's sheet forbids copper and vias under the inductor | Murata L p.7 | Layout rule, section 7 |
| m13 | Test-point list is too short for a board that is never prototyped | report 7.5 | Section 8 |
| m14 | TPS259531DSGR: 13 pieces at DigiKey India | section 1 | Check other distributors before the schematic |
| m15 | eFuse limit 2.0 A is above what a 1.5 A source advertises. In a short the source must protect itself | calc §1: 1.84–2.14 A | Keep 2.0 A. 1.47 kΩ (1.29–1.50 A) would clip normal audio peaks of 1.35 A. Note it |
| m16 | "PSD" wording: a device with D+/D− wired is not a power-sinking-only device in Type-C terms | Type-C §4.6.2.1 p.218–219 | Wording only |

## 6. Verdicts on the items the coordinator sent

**First message (datasheet library)**

| Item | Verdict |
|---|---|
| A1. ILIMF 1.45–2.45 A is at 12 V, 25 °C only | Confirmed (TPS6216x p.6). See m7. Solved by M1 |
| A2. Is 3.3 µH the right value? | No, keep 2.2 µH. TI's 3.3 µH advice is for getting the full 1 A at low input (p.15). The need here is 0.52 A. The 3.3 µH part of the same series (DFE252012F-3R3M=P2) has 135 mΩ max and 2.5 A saturation (Murata L p.2): worse on both. TI's own inductor list uses 1.3–1.9 A parts (p.15) |
| A3. IOVDD max 3.3 V against 3.43 V | Confirmed, and the eFuse-write limit is a second 3.30 V ceiling. Fix: M1 |
| A4. MAX98357A range 5.5 V against the clamp | Worse than stated: the ceiling is 5.9 V (m1). Under the 6 V absolute maximum by 0.1 V. Acceptable only as a fault condition |
| A5. Murata "no copper under the coil" and "recommended: NO" | Layout rule confirmed (p.7). The status flag and any newer part (DFE252012P/PD) **could not be verified**: Murata's product pages need JavaScript and I was told not to use the browser. Open item, section 9 |
| A6. 5 µs short-circuit response is typical | Confirmed (TPS2595 p.7); so are tLIM and tOVC. Consequence: the stress during a short falls on the source and cable for a time TI does not bound. No fix available in this part; note it |

**Second message (passives selection)**

| Item | Verdict |
|---|---|
| C1. CC sensing | B1. Rd whole + 100 kΩ / 100 kΩ + 100 nF. Split Rd rejected |
| C2. EN divider 220 kΩ / 100 kΩ | Agree. With 1 % parts and leakage (calc §10): turn-on 3.54–4.14 V, turn-off 3.23–3.82 V; EN 5.70 V at 18 V, 6.34 V at 20 V; EN reaches 6 V at 18.9 V and 7 V at 22.1 V. Turn-off is below the 4.0 V Type-C minimum. Turn-on can be 4.14 V: fine, because the eFuse turns on with no load, when VBUS is at least 4.75 V. A plain divider cannot give both "on below 4.0 V" and "EN ≤ 6 V at 20 V". With the SMAJ12A of M2 the input cannot stay above about 15 V, so EN stays under 5 V |
| C3. Selected capacitors | All pass. C1 3.45–5.25 µF against the Type-C 1–10 µF sink limit. C2 4.71 µF minimum: TI gives no minimum for the TPS62162; the TPS629210 needs 3 µF effective. C3 + C4 27.6–50 µF plus the module: inside the proven 8–240 µF range of TPS6216x Table 2 (p.14) and the TPS629210's 10–100 µF. 16 V rating of C2/C5: steady worst case is 5.9 V, 2.7 ×. A fast surge on a live input reaches the 5 V rail before the clamp acts (time constant 0.3–0.6 µs against tOVC 5 µs typ); the capacitors are safe, the amplifier is the weak part, and the TVS of M2 is what limits that surge (calc §12) |
| C4. RILM 1.02 kΩ: 1.84–2.14 A new, 1.79–2.20 A end of life | Agree; I get 1.839–2.144 A new (calc §1). Interpolated: TI tests 487 Ω, 1780 Ω and 4420 Ω only (p.7, by design and characterisation). Minimum 1.79 A is 1.33 × the 1.35 A normal peak |

**Third message (digital review)**

| Item | Verdict |
|---|---|
| D1. Regulator for the 3.034–3.300 V window | M1: TPS629210DRLR, 43.2 kΩ / 10.0 kΩ 0.1 %, forced PWM, 3.152–3.225 V. 11 303 in stock at DigiKey India |
| D2. Speaker fault and 2.2 Ω resistor | M3: agree, with a fusible flameproof type and 5.9 V as the ceiling. A supply-side fix does not work |
| D3. CC network 5.1 kΩ + 100 kΩ / 100 kΩ + 100 nF | B1: same network chosen |

## 7. Checked and found correct

| Item | Evidence |
|---|---|
| Rd 5.1 kΩ 1 % on both CC pins; dead-battery attach works because Rd is a plain resistor | Type-C Table 4-25 p.236 |
| C1 on VBUS under the 10 µF sink limit; the rest of the capacitance is hidden behind the eFuse at attach | Type-C Table 4-3 |
| RILM 1.02 kΩ gives 2.00 A nominal | TPS2595 Eq. 4 p.21; calc §1 |
| eFuse turn-off below 4.0 V with either divider | calc §2, §10 |
| No reverse-current stress at unplug: OUT falls faster than IN | TPS2595 p.5 (OUT ≤ IN + 0.3 V); C1 only feeds 175–250 µA and the divider |
| Supervisor variant: 2.93 V is right; the 3.08 V variant could hold reset for ever | TLV809E p.8; calc §7 |
| Supervisor delay 130–270 ms covers the ESP32's supply settling time | TLV809E p.9; S3 DS |
| Flash minimum 2.7 V (the report marked it unverified) | Module DS Table 6-8 p.30 |
| Buck: 2.2 µH with 22–47 µF is a proven combination | TPS6216x Table 2 p.14 |
| Buck ripple and peak current at 0.52 A: 0.28–0.37 A pp, 0.70 A peak | calc §6 |
| Inductor current rating for the load: 2.3 A thermal, 3.3 A saturation against 0.70 A peak | Murata L p.2 |
| Amplifier bypass 10 µF + 0.1 µF; quiescent current 3.35 mA max; start-up clicks suppressed in any power sequence | MAX p.4, p.28, p.33 |
| Connector current rating 5 A on VBUS against 2.2 A worst case | `gct-USB4105-spec-revA3.pdf` §4 |
| TPD4E05U06 on CC: a faulty 20 V pull-up is limited to about 1.3 mA by the source's Rp | TPD4E05U06 p.6 |
| ESD on VBUS into C1: 8 kV from 150 pF is 1.2 µC, 0.26 V on 4.7 µF | The report's reasoning holds for a capacitor directly on VBUS. With the 1 Ω of M2 the TVS takes that role |

## 8. Layout rules and test points for the power section

**Layout rules, each from the part's own datasheet**

| Part | Rule | Source |
|---|---|---|
| eFuse | 0.1 µF at IN/GND with the smallest loop. RILM, CdVdt and the EN divider next to their pins, returned to the device's own ground, away from the buck's switch node. Ground pin and pad straight to the plane. Power path sized for twice the load | TPS2595 p.34 |
| TVS, damping | TVS at the connector, before anything else. C1 and its 1 Ω next to it | SLUAAL8 |
| Buck | Input capacitor at VIN/GND. Output capacitor's ground at the IC ground. Short SW–inductor–capacitor loop. VOS routed from the capacitor pad, away from SW and the inductor. Feedback resistors at the FB pin, R2 to quiet ground | TPS6216x p.26; SLVSGE0B layout section (to be read in full) |
| Inductor | No copper and no vias under the body except its own pads. No part touching it | Murata L p.7 |
| Module | 22 µF + 0.1 µF at the 3V3 pin. Short CHIP_PU trace | HDG p.8; Module DS p.41 |
| CC sense | 100 nF at the GPIO pin. The 100 kΩ series resistor near the connector so the long trace is the protected side | HDG p.21 |
| Supervisor | 0.1 µF at VDD | TLV809E p.16 |
| Amplifier | 0.1 µF + 10 µF at VDD. Wide supply, ground and output traces | MAX p.33 |
| Speaker resistor (M3) | Clear of plastic and of other parts. Copper for 1.3 W | calc §14 |

**Test points (labelled, on one side)**

| Net | Why |
|---|---|
| VBUS | Source voltage under load |
| 5V0 | eFuse output, clamp level |
| 3V3 | Must read 3.15–3.23 V |
| GND × 3 (near eFuse, buck, module) | Probe returns |
| CHIP_PU | Supervisor timing |
| EFUSE_EN | Divider check |
| EFUSE_ILM | Current-limit resistor present. Do not load it |
| EFUSE_FLT | Trip indication, even if no GPIO reads it |
| CC1, CC2 | Source advertisement at the connector |
| CC1_SENSE, CC2_SENSE | What the ADC sees |
| BUCK_PG | Regulator in regulation (open drain, needs a pull-up to be readable) |
| BL_GATE, SD_MODE | Firmware control of the two big loads |
| GPIO0, U0TXD, U0RXD, USB D+, D− | Already listed or needed for flashing |

No test point on the buck's switch node: it adds noise for no benefit.

## 9. Not verified, and what is missing

| Item | What is missing |
|---|---|
| Murata DFE252012F status ("recommended: NO") and newer parts | Murata's pages need JavaScript. Needs the browser or a written reply from Murata |
| TPS629210DRLR | Tables on p.3–6, 11, 14, 16, 20–21 were read. The whole sheet (PG handling, layout, thermal) must be read and the file added to the library before the schematic |
| TPS259470ARPW and TVS2200 (20 V option) | Only key tables read. Not a full check. Out of stock |
| SMAJ12A | Vishay sheet read for the electrical row only. Maker choice, exact orderable part and stock not checked |
| 2.2 Ω fusible resistor | No part selected |
| Speaker coil DC resistance and inductance | Not on PUI's sheet. Ask PUI |
| Hot-plug figures | Model only: fitted capacitance curve, no contact bounce |
| ESP32 current over temperature | Espressif gives 25 °C typical-peak figures only |
| ADC accuracy over temperature | Not given by Espressif |
| GPIO behaviour with no supply | Not given by Espressif. B1's network is safe either way |
| Quick-charge adapters | Whether the ESP32's D+ pull-up could make a QC charger raise its voltage was not checked. It belongs with the USB data lines |
| USB Type-C revision | Release 2.0 (2019) was used. Later releases exist. The CC tables used here are not known to have changed; not checked against the latest |
| analog.com | Refused scripted download twice. The repo copy of the MAX98357A sheet was used |
| Other distributors | Only DigiKey India was read |

Documents used that are not in the repo library (scratch folder
a scratch folder (`review-power/ds/`), and `ds2/` for the TVS):

| Document | Number, revision | SHA-256 (first 16) |
|---|---|---|
| USB Type-C Specification | Release 2.0, August 2019 | 87d15160bf8bd251 |
| TPS629210 | SLVSGE0B, January 2022 | e8262c1f7cad72f1 |
| TPS25947 | SLVSFC9C, May 2026 | 8f96de3899030916 |
| TPS25200 (looked at, rejected: 20 V absolute maximum, enable pin needs a clamp) | SLVSCJ0F, July 2025 | a73f82cc605addc5 |
| TVS2200 | SLVSED5C, August 2023 | 9379eb8e99006741 |
| TI "How to Solve Voltage Overshoot While Hot Plugging" | SLUAAL8, May 2023 | 05ba68c6736a8a34 |
| Vishay SMAJ5.0A–SMAJ188CA | revision 09-Jan-2024 | b8617e715805bb32 |

## 10. Change list for the lead

| Block | Change | Parts |
|---|---|---|
| CC sense | 100 kΩ series + 100 kΩ to ground + 100 nF per CC pin | +6 |
| Buck | TPS62162DSGR → TPS629210DRLR; 43.2 kΩ and 10.0 kΩ 0.1 % | +2 |
| VBUS input | 1 Ω in series with C1; 0.1 µF at IN; SMAJ12A | +3 |
| eFuse | CdVdt 22 nF; EN divider top 220 kΩ; FLT pull-up 100 kΩ (or test point) | +1 or +2 |
| Speaker | 2.2 Ω fusible flameproof resistor in series | +1 |
| Backlight | 130 Ω → 137 Ω | 0 |
| Documents | 5.9 V as the 5 V ceiling; power budget rows; survivable input range; UP-008 wording; section 5.1 diagram | 0 |
| Firmware | CC reading rules; 500 mA limits; power-loss-safe storage | 0 |

Files in this folder:

- `README.md`: this review.
- `power-review-calc.py`: all calculations. SHA-256 `cf5fdd46…f986bcc`.
- `power-review-calc-output.txt`: its output, final run. SHA-256 `dcd0eaf5…b8004e8c`.
- `power-review-calc-output-run1-failed.txt` to `-run5-superseded.txt`: earlier runs, kept unchanged.
