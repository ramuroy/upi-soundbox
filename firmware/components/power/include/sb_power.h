/*
 * sb_power.h - what the USB-C source offers, read from the CC pins, and the
 * limits the device runs with (decision UP-008).
 *
 * Pure logic. The platform layer samples the two CC pins with the ADC and
 * passes the readings in millivolts. No allocation, no floating point.
 *
 * THE CIRCUIT
 *   Each CC pin has its own Rd = 5.1 kOhm 1 % to ground and goes to an ADC
 *   input. The source pulls ONE of the two pins up through Rp (which one
 *   depends on which way round the plug is). The size of Rp says how much
 *   current the sink may draw, and shows as a voltage across Rd.
 *
 * THE THRESHOLDS
 *   From the USB Type-C Cable and Connector Specification, Release 2.0,
 *   August 2019, Table 4-36 "Voltage on Sink CC pins (Multiple Source
 *   Current Advertisements)", page 241 (read from the specification itself
 *   on 25 December 2026):
 *
 *     Detection     Min voltage   Max voltage   Threshold
 *     vRa             -0.25 V       0.15 V        0.2 V
 *     vRd-Connect      0.25 V       2.04 V
 *     vRd-USB          0.25 V       0.61 V        0.66 V
 *     vRd-1.5          0.70 V       1.16 V        1.23 V
 *     vRd-3.0          1.31 V       2.04 V
 *
 *   So a pin reads: below 0.2 V nothing (open, or the Ra of a powered
 *   cable); 0.2 to 0.66 V Default USB power; 0.66 to 1.23 V 1.5 A; above
 *   1.23 V 3.0 A. 2.04 V is the most a compliant source can put across a
 *   5.1 kOhm +/-10 % Rd (Table 4-25, page 236; 2.18 V with a +/-20 % Rd).
 *
 * HYSTERESIS
 *   Each threshold has a band around it. A pin moves up a level at
 *   threshold + h and down at threshold - h:
 *       0.20 V  h = 20 mV   up at 220 mV, down below 180 mV
 *       0.66 V  h = 15 mV   up at 675 mV, down below 645 mV
 *       1.23 V  h = 20 mV   up at 1250 mV, down below 1210 mV
 *   Every switching point stays at least SB_POWER_BAND_MARGIN_MV (20 mV,
 *   twice the +/-10 mV error of the calibrated ADC) clear of the voltage
 *   ranges the specification allows on either side, so a compliant source
 *   is never misread and a reading that sits on a threshold cannot chatter:
 *       150 < 180, 220 < 250;   610 < 645, 675 < 700;   1160 < 1210, 1250 < 1310
 *   (static assertions in sb_power.c check this arithmetic).
 *
 * ABOVE THE SPECIFIED RANGE
 *   A reading above cfg.over_mv (default 2200 mV, above even the 2.18 V of a
 *   +/-20 % Rd) cannot come from a working Rd: the resistor is open or the
 *   pin is shorted to a supply. The reading then says nothing about the
 *   source, so the class is "none" (limited) with SB_POWER_FLAG_CC_OVER set.
 *   The hardware report plans the ADC at an attenuation that saturates near
 *   1.6 V. With that range the fault cannot be seen: a saturated reading is
 *   inside vRd-3.0 and is classed 3.0 A, as the report says. The platform
 *   layer must pass the saturated value as it is and must never invent a
 *   higher one. (See the README: an ADC range that reaches 2.3 V would let
 *   this check work.)
 *
 * THE TWO PINS TOGETHER
 *     CC1        CC2        class      meaning
 *     nothing    nothing    none       no advertisement: a cable with no Rp
 *                                      (out of specification) or a broken CC
 *     level      nothing    by level   normal; the plug is the CC1 way round
 *     nothing    level      by level   normal; the plug is the CC2 way round
 *     level      level      default    Rp on both pins is a debug accessory
 *                                      or a wrong cable, not a charger; the
 *                                      two Rd then also load one Rp and the
 *                                      voltage reads low. Never more than
 *                                      Default. SB_POWER_FLAG_BOTH_CC is set.
 *     over       any        none       see above. SB_POWER_FLAG_CC_OVER.
 *
 * DEBOUNCE IN TIME
 *   The class is decided level by level. For each of Default, 1.5 A and
 *   3.0 A the question is "do the pins show at least this much?", and the
 *   answer is filtered on its own:
 *     - Granted, it is taken away when the pins have shown less for
 *       cfg.downgrade_ms (default 15 ms). Time showing less is added up;
 *       time showing enough takes it off again at a quarter of the rate. So
 *       one break shorter than downgrade_ms changes nothing, an unbroken
 *       drop takes effect after exactly downgrade_ms, and readings that
 *       keep flipping (bad more than a fifth of the time) count as a drop.
 *       A level is only ever taken away on a sample that itself shows less.
 *     - Not granted, it is granted when the pins have shown enough for
 *       cfg.upgrade_ms (default 150 ms), counted from the first sample that
 *       showed it. Breaks are measured the same way as above: a short one
 *       does not restart the time, downgrade_ms worth of them does. A level
 *       is only ever granted on a sample that itself shows enough.
 *   The class is the highest level granted with every level below it
 *   granted too. Losing a level loses every level above it.
 *   From the specification (Release 2.0):
 *     - A sink "shall not transition until the new vRd has been stable for
 *       at least tRpValueChange" (4.5.2.3), and tRpValueChange is 10 ms min,
 *       20 ms max when USB PD signalling cannot be detected, which is this
 *       device (Table 4-31, page 239). A PD-capable charger keeps sending
 *       PD messages on CC to a sink that does not answer; they last a few
 *       milliseconds and an ADC sample can land on one. The filter is what
 *       keeps such a sample from changing anything.
 *     - On a change to a lower advertisement the sink must have reduced its
 *       current within tSinkAdj = 60 ms (Table 4-29, page 237).
 *   With the default sample period of 5 ms, a drop is acted on between
 *   15 ms and 15 + 5 = 20 ms after it happened (the change can fall just
 *   after a sample). That is inside the 10 to 20 ms window and leaves 40 ms
 *   of the 60 ms for the platform layer to dim the backlight and turn the
 *   volume down. Going up is slower on purpose (the attach debounce
 *   tCCDebounce is 100 to 200 ms): nothing is lost by waiting.
 *   If samples stop for longer than cfg.max_gap_ms, the blind time counts
 *   for nothing and every level that was on its way up starts its time
 *   again: no decision is taken across a gap.
 *
 * AT START-UP
 *   The class is "none" (limited) until the pins have shown something
 *   better for upgrade_ms. The device never assumes a strong source.
 *
 * THE POLICY (UP-008)
 *   3.0 A and 1.5 A: full backlight, full volume, no warning.
 *   Default and none: backlight and volume capped, and the warning
 *   "Use a 5 V USB-C adapter for full volume".
 *   UP-008 gives no numbers for the caps. The defaults here are PAPER VALUES
 *   from the power budget (hardware report, section 5.6) and must be set
 *   again on real hardware:
 *     A Default source gives 500 mA. The 3.3 V rail alone may take 400 mA
 *     at 5.0 V in (ESP32-S3 at its design maximum), which leaves 100 mA for
 *     the backlight (95 mA at 100 %) and the amplifier (350 mA at full
 *     volume, of which 3.35 mA is quiescent).
 *       backlight 40 %: 0.40 * 95 mA                    = 38 mA
 *       volume    40 %: 0.40^2 * 346.65 mA + 3.35 mA    = 59 mA
 *                       (output power, and so supply current, goes with the
 *                        square of the amplitude)
 *       total                                           = 97 mA <= 100 mA
 *     Below 5.0 V the 3.3 V rail takes more and nothing is left over; the
 *     hardware report (5.7) already says Default power "cannot be
 *     guaranteed". The caps make trouble rarer, they do not rule it out.
 *   volume_max_pct is a percentage of full-scale amplitude (a linear gain),
 *   where 100 is the loudest setting the firmware allows.
 */
#ifndef SB_POWER_H
#define SB_POWER_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* USB Type-C R2.0, Table 4-36: thresholds and range limits, in millivolts. */
#define SB_POWER_VRA_MAX_MV 150u
#define SB_POWER_VRA_THRESHOLD_MV 200u
#define SB_POWER_VRD_USB_MIN_MV 250u
#define SB_POWER_VRD_USB_MAX_MV 610u
#define SB_POWER_VRD_USB_THRESHOLD_MV 660u
#define SB_POWER_VRD_1A5_MIN_MV 700u
#define SB_POWER_VRD_1A5_MAX_MV 1160u
#define SB_POWER_VRD_1A5_THRESHOLD_MV 1230u
#define SB_POWER_VRD_3A0_MIN_MV 1310u
#define SB_POWER_VRD_3A0_MAX_MV 2040u

/* Hysteresis half-widths around the three thresholds. */
#define SB_POWER_HYST_OPEN_MV 20u
#define SB_POWER_HYST_USB_MV 15u
#define SB_POWER_HYST_1A5_MV 20u
#define SB_POWER_HYST_OVER_MV 20u
/* Every switching point keeps this distance from the specified ranges. */
#define SB_POWER_BAND_MARGIN_MV 20u

/* USB Type-C R2.0 timing, Tables 4-29 and 4-31, in milliseconds. */
#define SB_POWER_T_RP_VALUE_CHANGE_MIN_MS 10u
#define SB_POWER_T_RP_VALUE_CHANGE_MAX_MS 20u
#define SB_POWER_T_SINK_ADJ_MAX_MS 60u
/* Time kept back for the platform layer to apply a lower limit. */
#define SB_POWER_APPLY_BUDGET_MS 20u

/* The warning of decision UP-008, word for word. */
#define SB_POWER_WARNING_TEXT "Use a 5 V USB-C adapter for full volume"

/* What the source advertises. The order is the order of strength. */
typedef enum {
    SB_POWER_NONE = 0, /* no valid advertisement seen */
    SB_POWER_DEFAULT,  /* Default USB power: 500 mA */
    SB_POWER_1A5,      /* 1.5 A */
    SB_POWER_3A0       /* 3.0 A */
} sb_power_class_t;

/* What one CC pin reads. */
typedef enum {
    SB_POWER_CC_OPEN = 0, /* below vRa threshold: nothing, or Ra */
    SB_POWER_CC_USB,      /* vRd-USB */
    SB_POWER_CC_1A5,      /* vRd-1.5 */
    SB_POWER_CC_3A0,      /* vRd-3.0 */
    SB_POWER_CC_OVER      /* above anything a working Rd can show */
} sb_power_cc_level_t;

#define SB_POWER_FLAG_BOTH_CC 0x01u /* both pins carry a pull-up */
#define SB_POWER_FLAG_CC_OVER 0x02u /* a pin reads above cfg.over_mv */

typedef struct {
    uint16_t sample_period_ms;     /* how often sb_power_sample() is called */
    uint16_t upgrade_ms;           /* time a stronger class must show */
    uint16_t downgrade_ms;         /* time a weaker class must show */
    uint16_t max_gap_ms;           /* a longer gap between samples restarts timing */
    uint16_t over_mv;              /* readings above this are a fault */
    uint8_t limited_backlight_pct; /* cap on a Default or unknown source */
    uint8_t limited_volume_pct;    /* cap on a Default or unknown source */
} sb_power_cfg_t;

#define SB_POWER_DEFAULT_SAMPLE_PERIOD_MS 5u
#define SB_POWER_DEFAULT_UPGRADE_MS 150u
#define SB_POWER_DEFAULT_DOWNGRADE_MS 15u
#define SB_POWER_DEFAULT_MAX_GAP_MS 20u
#define SB_POWER_DEFAULT_OVER_MV 2200u
#define SB_POWER_DEFAULT_LIMITED_BACKLIGHT_PCT 40u /* paper value */
#define SB_POWER_DEFAULT_LIMITED_VOLUME_PCT 40u    /* paper value */

typedef struct {
    bool limited;              /* true on a Default or unknown source */
    uint8_t backlight_max_pct; /* 0..100 */
    uint8_t volume_max_pct;    /* 0..100, linear amplitude */
    const char *warning;       /* text to show, or NULL for none */
} sb_power_policy_t;

/* The filter of one level ("at least Default", "at least 1.5 A", ...). */
typedef struct {
    bool on;            /* granted */
    bool have_good;     /* not granted: the pins have started to show it */
    uint32_t charge_q;  /* time showing less, in quarter-ms, leaking away */
    sb_ms_t good_since; /* first sample of the showing that is being timed */
} sb_power_level_filter_t;

/* All fields are private to sb_power.c. */
typedef struct {
    sb_power_cfg_t cfg;
    sb_power_class_t cls;       /* the debounced class: what the device acts on */
    sb_power_class_t last_cand; /* what the previous sample showed */
    bool have_sample;
    sb_ms_t last_sample;
    sb_power_level_filter_t filter[3]; /* Default, 1.5 A, 3.0 A */
    uint8_t level[2];           /* sb_power_cc_level_t of CC1 and CC2, with hysteresis */
    uint8_t active_cc;          /* 0 unknown, 1 = CC1, 2 = CC2 */
    uint8_t flags;
} sb_power_t;

/* Fill cfg with the documented defaults. */
void sb_power_cfg_default(sb_power_cfg_t *cfg);

/*
 * Is the configuration acceptable?
 *   sample_period_ms >= 1
 *   downgrade_ms >= 10 (tRpValueChange) and
 *   downgrade_ms + sample_period_ms <= 60 - 20 (tSinkAdj less the budget
 *       for applying the limit)
 *   upgrade_ms >= downgrade_ms
 *   max_gap_ms >= sample_period_ms
 *   over_mv >= 2040 + 2 * 20 (clear of vRd-3.0) and over_mv <= 5500
 *   both caps <= 100
 */
bool sb_power_cfg_valid(const sb_power_cfg_t *cfg);

/*
 * Start: class "none", limited. cfg may be NULL for the defaults. If cfg is
 * not acceptable the defaults are used and the function returns false.
 */
bool sb_power_init(sb_power_t *p, const sb_power_cfg_t *cfg);

/*
 * One sample of both pins, in millivolts across Rd, at time now (monotonic;
 * if it goes backwards it is held). Call every cfg.sample_period_ms.
 * Returns true when the debounced class changed with this sample: the
 * caller then reads sb_power_get_policy() and applies it at once.
 */
bool sb_power_sample(sb_power_t *p, uint32_t cc1_mv, uint32_t cc2_mv, sb_ms_t now);

/* The debounced class. SB_POWER_NONE before the first decision. */
sb_power_class_t sb_power_class(const sb_power_t *p);

/* Which pin carries the advertisement: 1 or 2, or 0 when that is not known
 * (class none, or both pins pulled up). For information only. */
uint8_t sb_power_active_cc(const sb_power_t *p);

/* SB_POWER_FLAG_* bits that go with the debounced class. */
uint8_t sb_power_flags(const sb_power_t *p);

/* The limits for the debounced class. */
void sb_power_get_policy(const sb_power_t *p, sb_power_policy_t *out);

/* The limits for any class under a configuration (NULL: the defaults). */
void sb_power_policy_for(const sb_power_cfg_t *cfg, sb_power_class_t cls, sb_power_policy_t *out);

/*
 * The "power" field of the status message (protocol.md 5.1): "default",
 * "1500" or "3000". The protocol has no value for "none"; it is reported as
 * "default", the weakest value there is, because the device runs with the
 * same limits in both cases.
 */
const char *sb_power_status_string(sb_power_class_t cls);

/* The current the class allows, in mA: 0 (none: nothing was advertised),
 * 500, 1500 or 3000. */
uint32_t sb_power_current_limit_ma(sb_power_class_t cls);

/*
 * The CC voltage behind a resistor divider: sense_mv * num / den, for
 * sb_power_sample(). The board decides between "500 mA" and "more" at
 * decide_mv on the divided pin, and a reading less than or exactly dead_mv
 * above that level is not trusted: it is given back as the highest valid
 * "500 mA" voltage. The error is then always on the side of drawing less.
 * den = 0 gives 0 (nothing advertised, limited).
 */
uint32_t sb_power_cc_from_sense(uint32_t sense_mv, uint32_t num, uint32_t den,
                                uint32_t decide_mv, uint32_t dead_mv);

/*
 * The level of one pin from a reading and the pin's previous level (this is
 * where the hysteresis is). Exposed for tests and diagnostics.
 */
sb_power_cc_level_t sb_power_cc_level_next(sb_power_cc_level_t prev, uint32_t mv,
                                           uint32_t over_mv);

/* The level of one pin from a single reading with the plain specification
 * thresholds and no history. Used for the very first sample. */
sb_power_cc_level_t sb_power_cc_level_plain(uint32_t mv, uint32_t over_mv);

/* The class that two pin levels mean, with the pin and the flags. active_cc
 * and flags may be NULL. */
sb_power_class_t sb_power_combine(sb_power_cc_level_t cc1, sb_power_cc_level_t cc2,
                                  uint8_t *active_cc, uint8_t *flags);

#ifdef __cplusplus
}
#endif

#endif /* SB_POWER_H */
