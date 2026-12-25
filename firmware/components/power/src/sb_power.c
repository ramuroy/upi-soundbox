/*
 * sb_power.c - USB-C source classification from the CC pins, and the
 * UP-008 limits. The thresholds, their source and the reasoning are in
 * sb_power.h.
 */
#include "sb_power.h"

#include <string.h>

/* The switching points of the hysteresis. */
#define OPEN_UP_MV (SB_POWER_VRA_THRESHOLD_MV + SB_POWER_HYST_OPEN_MV)       /* 220 */
#define OPEN_DOWN_MV (SB_POWER_VRA_THRESHOLD_MV - SB_POWER_HYST_OPEN_MV)     /* 180 */
#define USB_UP_MV (SB_POWER_VRD_USB_THRESHOLD_MV + SB_POWER_HYST_USB_MV)     /* 675 */
#define USB_DOWN_MV (SB_POWER_VRD_USB_THRESHOLD_MV - SB_POWER_HYST_USB_MV)   /* 645 */
#define A15_UP_MV (SB_POWER_VRD_1A5_THRESHOLD_MV + SB_POWER_HYST_1A5_MV)     /* 1250 */
#define A15_DOWN_MV (SB_POWER_VRD_1A5_THRESHOLD_MV - SB_POWER_HYST_1A5_MV)   /* 1210 */

/* Each switching point is clear of the ranges of Table 4-36 by the margin,
 * so a compliant source cannot be misread and cannot chatter. */
_Static_assert(OPEN_DOWN_MV >= SB_POWER_VRA_MAX_MV + SB_POWER_BAND_MARGIN_MV, "vRa margin");
_Static_assert(OPEN_UP_MV + SB_POWER_BAND_MARGIN_MV <= SB_POWER_VRD_USB_MIN_MV, "vRd-USB low");
_Static_assert(USB_DOWN_MV >= SB_POWER_VRD_USB_MAX_MV + SB_POWER_BAND_MARGIN_MV, "vRd-USB high");
_Static_assert(USB_UP_MV + SB_POWER_BAND_MARGIN_MV <= SB_POWER_VRD_1A5_MIN_MV, "vRd-1.5 low");
_Static_assert(A15_DOWN_MV >= SB_POWER_VRD_1A5_MAX_MV + SB_POWER_BAND_MARGIN_MV, "vRd-1.5 high");
_Static_assert(A15_UP_MV + SB_POWER_BAND_MARGIN_MV <= SB_POWER_VRD_3A0_MIN_MV, "vRd-3.0 low");
/* The default "over" point is clear of the top of vRd-3.0. */
_Static_assert(SB_POWER_DEFAULT_OVER_MV - SB_POWER_HYST_OVER_MV >=
                   SB_POWER_VRD_3A0_MAX_MV + SB_POWER_BAND_MARGIN_MV,
               "over-voltage point too close to vRd-3.0");
/* The default times: at least tRpValueChange, and a drop is acted on
 * within tRpValueChange(max), well inside tSinkAdj. */
_Static_assert(SB_POWER_DEFAULT_DOWNGRADE_MS >= SB_POWER_T_RP_VALUE_CHANGE_MIN_MS, "too fast");
_Static_assert(SB_POWER_DEFAULT_DOWNGRADE_MS + SB_POWER_DEFAULT_SAMPLE_PERIOD_MS <=
                   SB_POWER_T_RP_VALUE_CHANGE_MAX_MS,
               "a drop must be acted on within tRpValueChange(max)");
_Static_assert(SB_POWER_DEFAULT_DOWNGRADE_MS + SB_POWER_DEFAULT_SAMPLE_PERIOD_MS +
                       SB_POWER_APPLY_BUDGET_MS <= SB_POWER_T_SINK_ADJ_MAX_MS,
               "a drop must be applied within tSinkAdj");
_Static_assert(SB_POWER_DEFAULT_UPGRADE_MS >= SB_POWER_DEFAULT_DOWNGRADE_MS, "upgrade slower");

/* The lowest "over" point a configuration may ask for, and the highest. */
#define OVER_MV_MIN (SB_POWER_VRD_3A0_MAX_MV + SB_POWER_HYST_OVER_MV + SB_POWER_BAND_MARGIN_MV)
#define OVER_MV_MAX 5500u

void sb_power_cfg_default(sb_power_cfg_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    cfg->sample_period_ms = SB_POWER_DEFAULT_SAMPLE_PERIOD_MS;
    cfg->upgrade_ms = SB_POWER_DEFAULT_UPGRADE_MS;
    cfg->downgrade_ms = SB_POWER_DEFAULT_DOWNGRADE_MS;
    cfg->max_gap_ms = SB_POWER_DEFAULT_MAX_GAP_MS;
    cfg->over_mv = SB_POWER_DEFAULT_OVER_MV;
    cfg->limited_backlight_pct = SB_POWER_DEFAULT_LIMITED_BACKLIGHT_PCT;
    cfg->limited_volume_pct = SB_POWER_DEFAULT_LIMITED_VOLUME_PCT;
}

bool sb_power_cfg_valid(const sb_power_cfg_t *cfg)
{
    if (cfg == NULL) {
        return false;
    }
    /* All fields are 16 bits or less, so the sums below fit an unsigned int. */
    return cfg->sample_period_ms >= 1u &&
           cfg->downgrade_ms >= SB_POWER_T_RP_VALUE_CHANGE_MIN_MS &&
           (uint32_t)cfg->downgrade_ms + cfg->sample_period_ms + SB_POWER_APPLY_BUDGET_MS <=
               SB_POWER_T_SINK_ADJ_MAX_MS &&
           cfg->upgrade_ms >= cfg->downgrade_ms &&
           cfg->max_gap_ms >= cfg->sample_period_ms &&
           cfg->over_mv >= OVER_MV_MIN && cfg->over_mv <= OVER_MV_MAX &&
           cfg->limited_backlight_pct <= 100u && cfg->limited_volume_pct <= 100u;
}

bool sb_power_init(sb_power_t *p, const sb_power_cfg_t *cfg)
{
    bool ok = true;

    if (p == NULL) {
        return false;
    }
    memset(p, 0, sizeof *p);
    if (cfg == NULL) {
        sb_power_cfg_default(&p->cfg);
    } else if (sb_power_cfg_valid(cfg)) {
        p->cfg = *cfg;
    } else {
        sb_power_cfg_default(&p->cfg);
        ok = false;
    }
    p->cls = SB_POWER_NONE; /* the weakest: limited until proven otherwise */
    p->last_cand = SB_POWER_NONE;
    p->level[0] = SB_POWER_CC_OPEN;
    p->level[1] = SB_POWER_CC_OPEN;
    return ok;
}

/* Keep an "over" point usable even if a caller passes nonsense. */
static uint32_t over_point(uint32_t over_mv)
{
    if (over_mv < OVER_MV_MIN) {
        return OVER_MV_MIN;
    }
    if (over_mv > OVER_MV_MAX) {
        return OVER_MV_MAX;
    }
    return over_mv;
}

uint32_t sb_power_cc_from_sense(uint32_t sense_mv, uint32_t num, uint32_t den,
                                uint32_t decide_mv, uint32_t dead_mv)
{
    uint64_t cc;

    if (den == 0u) {
        return 0;
    }
    cc = (uint64_t)sense_mv * num / den;
    if (cc > SB_POWER_VRD_USB_MAX_MV && sense_mv <= (uint64_t)decide_mv + dead_mv) {
        cc = SB_POWER_VRD_USB_MAX_MV;
    }
    return cc > UINT32_MAX ? UINT32_MAX : (uint32_t)cc;
}

sb_power_cc_level_t sb_power_cc_level_plain(uint32_t mv, uint32_t over_mv)
{
    if (mv < SB_POWER_VRA_THRESHOLD_MV) {
        return SB_POWER_CC_OPEN;
    }
    if (mv < SB_POWER_VRD_USB_THRESHOLD_MV) {
        return SB_POWER_CC_USB;
    }
    if (mv < SB_POWER_VRD_1A5_THRESHOLD_MV) {
        return SB_POWER_CC_1A5;
    }
    if (mv <= over_point(over_mv)) {
        return SB_POWER_CC_3A0;
    }
    return SB_POWER_CC_OVER;
}

/* The reading at or above which a pin leaves `level` upwards. */
static uint32_t up_point(sb_power_cc_level_t level, uint32_t over)
{
    switch (level) {
    case SB_POWER_CC_OPEN:
        return OPEN_UP_MV;
    case SB_POWER_CC_USB:
        return USB_UP_MV;
    case SB_POWER_CC_1A5:
        return A15_UP_MV;
    case SB_POWER_CC_3A0:
    case SB_POWER_CC_OVER:
    default:
        return over + SB_POWER_HYST_OVER_MV;
    }
}

/* The reading below which a pin leaves `level` downwards. */
static uint32_t down_point(sb_power_cc_level_t level, uint32_t over)
{
    switch (level) {
    case SB_POWER_CC_USB:
        return OPEN_DOWN_MV;
    case SB_POWER_CC_1A5:
        return USB_DOWN_MV;
    case SB_POWER_CC_3A0:
        return A15_DOWN_MV;
    case SB_POWER_CC_OVER:
        return over - SB_POWER_HYST_OVER_MV;
    case SB_POWER_CC_OPEN:
    default:
        return 0u;
    }
}

sb_power_cc_level_t sb_power_cc_level_next(sb_power_cc_level_t prev, uint32_t mv,
                                           uint32_t over_mv)
{
    uint32_t over = over_point(over_mv);
    int level = (int)prev;

    if (level < (int)SB_POWER_CC_OPEN || level > (int)SB_POWER_CC_OVER) {
        return sb_power_cc_level_plain(mv, over);
    }
    /* At most four steps each way: the levels are 0..4. */
    while (level < (int)SB_POWER_CC_OVER && mv >= up_point((sb_power_cc_level_t)level, over)) {
        level++;
    }
    while (level > (int)SB_POWER_CC_OPEN && mv < down_point((sb_power_cc_level_t)level, over)) {
        level--;
    }
    return (sb_power_cc_level_t)level;
}

static sb_power_class_t class_of_level(sb_power_cc_level_t level)
{
    switch (level) {
    case SB_POWER_CC_USB:
        return SB_POWER_DEFAULT;
    case SB_POWER_CC_1A5:
        return SB_POWER_1A5;
    case SB_POWER_CC_3A0:
        return SB_POWER_3A0;
    case SB_POWER_CC_OPEN:
    case SB_POWER_CC_OVER:
    default:
        return SB_POWER_NONE;
    }
}

sb_power_class_t sb_power_combine(sb_power_cc_level_t cc1, sb_power_cc_level_t cc2,
                                  uint8_t *active_cc, uint8_t *flags)
{
    sb_power_class_t cls = SB_POWER_NONE;
    uint8_t active = 0;
    uint8_t fl = 0;
    bool valid1 = cc1 == SB_POWER_CC_USB || cc1 == SB_POWER_CC_1A5 || cc1 == SB_POWER_CC_3A0;
    bool valid2 = cc2 == SB_POWER_CC_USB || cc2 == SB_POWER_CC_1A5 || cc2 == SB_POWER_CC_3A0;
    bool open1 = cc1 == SB_POWER_CC_OPEN;
    bool open2 = cc2 == SB_POWER_CC_OPEN;

    if ((!valid1 && !open1) || (!valid2 && !open2)) {
        /* A pin above the possible range (or a level that does not exist):
         * the reading means nothing. */
        fl = SB_POWER_FLAG_CC_OVER;
    } else if (valid1 && valid2) {
        fl = SB_POWER_FLAG_BOTH_CC;
        cls = SB_POWER_DEFAULT; /* never more than Default */
    } else if (valid1) {
        cls = class_of_level(cc1);
        active = 1;
    } else if (valid2) {
        cls = class_of_level(cc2);
        active = 2;
    }
    if (active_cc != NULL) {
        *active_cc = active;
    }
    if (flags != NULL) {
        *flags = fl;
    }
    return cls;
}

/*
 * One level's filter, one sample.
 *   shows       this sample shows at least this level
 *   showed      the previous sample did (it stands for the time since then)
 *   dt          time since the previous sample; 0 across a gap
 *   gap         the previous sample is too old to count, or there is none
 */
static void filter_step(sb_power_level_filter_t *f, const sb_power_cfg_t *cfg, bool shows,
                        bool showed, uint32_t dt, bool gap, sb_ms_t now)
{
    /* cfg->downgrade_ms and dt are at most 65535, so nothing here overflows:
     * charge_q stays at or below 8 * 65535 and grows by at most 4 * 65535. */
    uint32_t limit_q = 4u * (uint32_t)cfg->downgrade_ms;

    if (showed) {
        f->charge_q = f->charge_q > dt ? f->charge_q - dt : 0u;
    } else {
        /* Kept to twice the limit: room for a sample that shows enough to
         * take a little off before the next one that shows less is judged. */
        f->charge_q += 4u * dt;
        if (f->charge_q > 2u * limit_q) {
            f->charge_q = 2u * limit_q;
        }
    }

    if (f->on) {
        if (!shows && f->charge_q >= limit_q) {
            f->on = false;
            f->have_good = false;
            f->charge_q = 0;
        }
        return;
    }
    if (gap) {
        f->have_good = false;
    }
    if (!shows) {
        if (f->charge_q >= limit_q) {
            f->have_good = false; /* a real break: start again */
            f->charge_q = 0;
        }
        return;
    }
    if (!f->have_good) {
        f->have_good = true;
        f->good_since = now;
        f->charge_q = 0;
    }
    if (now - f->good_since >= (sb_ms_t)cfg->upgrade_ms) {
        f->on = true;
        f->charge_q = 0;
    }
}

bool sb_power_sample(sb_power_t *p, uint32_t cc1_mv, uint32_t cc2_mv, sb_ms_t now)
{
    sb_power_class_t cand;
    sb_power_class_t cls;
    uint8_t active = 0;
    uint8_t flags = 0;
    uint32_t dt = 0;
    bool gap = true;
    unsigned k;

    if (p == NULL) {
        return false;
    }
    if (p->have_sample && now < p->last_sample) {
        now = p->last_sample; /* the clock never goes backwards here */
    }
    if (!p->have_sample) {
        p->level[0] = (uint8_t)sb_power_cc_level_plain(cc1_mv, p->cfg.over_mv);
        p->level[1] = (uint8_t)sb_power_cc_level_plain(cc2_mv, p->cfg.over_mv);
    } else {
        p->level[0] = (uint8_t)sb_power_cc_level_next((sb_power_cc_level_t)p->level[0], cc1_mv,
                                                      p->cfg.over_mv);
        p->level[1] = (uint8_t)sb_power_cc_level_next((sb_power_cc_level_t)p->level[1], cc2_mv,
                                                      p->cfg.over_mv);
        if (now - p->last_sample <= (sb_ms_t)p->cfg.max_gap_ms) {
            gap = false;
            dt = (uint32_t)(now - p->last_sample); /* at most max_gap_ms */
        }
    }

    cand = sb_power_combine((sb_power_cc_level_t)p->level[0], (sb_power_cc_level_t)p->level[1],
                            &active, &flags);

    /* Level k + 1 of 1..3 is "at least Default", "at least 1.5 A", "at
     * least 3.0 A": the classes in their order of strength. */
    for (k = 0; k < 3u; k++) {
        filter_step(&p->filter[k], &p->cfg, (unsigned)cand > k,
                    p->have_sample && (unsigned)p->last_cand > k, dt, gap, now);
    }
    p->have_sample = true;
    p->last_sample = now;
    p->last_cand = cand;

    /* Losing a level loses every level above it: they must be earned
     * again from the start. (Their filters run on separate timers, so
     * without this a higher one could outlive a lower one for a moment.) */
    for (k = 1; k < 3u; k++) {
        if (!p->filter[k - 1u].on && p->filter[k].on) {
            p->filter[k].on = false;
            p->filter[k].have_good = false;
            p->filter[k].charge_q = 0;
        }
    }

    /* The class is the highest level granted with all below it granted. */
    cls = SB_POWER_NONE;
    if (p->filter[0].on) {
        cls = SB_POWER_DEFAULT;
        if (p->filter[1].on) {
            cls = SB_POWER_1A5;
            if (p->filter[2].on) {
                cls = SB_POWER_3A0;
            }
        }
    }

    if (cand == cls) {
        /* The pin and the flags follow the readings that agree. */
        p->active_cc = active;
        p->flags = flags;
    }
    if (cls == p->cls) {
        return false;
    }
    if (cand != cls) {
        p->active_cc = 0;
        p->flags = 0;
    }
    p->cls = cls;
    return true;
}

sb_power_class_t sb_power_class(const sb_power_t *p)
{
    return p != NULL ? p->cls : SB_POWER_NONE;
}

uint8_t sb_power_active_cc(const sb_power_t *p)
{
    return p != NULL ? p->active_cc : 0u;
}

uint8_t sb_power_flags(const sb_power_t *p)
{
    return p != NULL ? p->flags : 0u;
}

void sb_power_policy_for(const sb_power_cfg_t *cfg, sb_power_class_t cls, sb_power_policy_t *out)
{
    sb_power_cfg_t def;

    if (out == NULL) {
        return;
    }
    if (cfg == NULL || !sb_power_cfg_valid(cfg)) {
        sb_power_cfg_default(&def);
        cfg = &def;
    }
    if (cls == SB_POWER_1A5 || cls == SB_POWER_3A0) {
        out->limited = false;
        out->backlight_max_pct = 100;
        out->volume_max_pct = 100;
        out->warning = NULL;
    } else {
        /* Default, none, and any value that is not a class at all. */
        out->limited = true;
        out->backlight_max_pct = cfg->limited_backlight_pct;
        out->volume_max_pct = cfg->limited_volume_pct;
        out->warning = SB_POWER_WARNING_TEXT;
    }
}

void sb_power_get_policy(const sb_power_t *p, sb_power_policy_t *out)
{
    if (p == NULL) {
        sb_power_policy_for(NULL, SB_POWER_NONE, out);
        return;
    }
    sb_power_policy_for(&p->cfg, p->cls, out);
}

const char *sb_power_status_string(sb_power_class_t cls)
{
    switch (cls) {
    case SB_POWER_1A5:
        return "1500";
    case SB_POWER_3A0:
        return "3000";
    case SB_POWER_NONE:
    case SB_POWER_DEFAULT:
    default:
        return "default";
    }
}

uint32_t sb_power_current_limit_ma(sb_power_class_t cls)
{
    switch (cls) {
    case SB_POWER_DEFAULT:
        return 500u;
    case SB_POWER_1A5:
        return 1500u;
    case SB_POWER_3A0:
        return 3000u;
    case SB_POWER_NONE:
    default:
        return 0u;
    }
}
