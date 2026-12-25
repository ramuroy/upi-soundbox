/* sb_sound.c - see sb_sound.h. */
#include "sb_sound.h"

#include <string.h>

/* A quarter of a sine wave in 64 steps, full scale 32767. */
static const int16_t quarter_sine[65] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512,
    10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868,
    19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319,
    26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113,
    31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757, 32767
};

/* phase: one turn is 2^32. */
static int32_t sine(uint32_t phase)
{
    uint32_t quadrant = phase >> 30;
    uint32_t within = (phase >> 14) & 0xFFFFu; /* 16 bits inside the quadrant */
    uint32_t i;
    int32_t a;
    int32_t b;
    int32_t v;

    if ((quadrant & 1u) != 0u) {
        within = 0x10000u - within;
    }
    i = within >> 10;
    a = quarter_sine[i];
    b = i < 64u ? quarter_sine[i + 1u] : a;
    v = a + (((b - a) * (int32_t)(within & 0x3FFu)) >> 10);
    return (quadrant & 2u) != 0u ? -v : v;
}

void sb_sound_clear(sb_sound_t *s)
{
    if (s != NULL) {
        memset(s, 0, sizeof *s);
    }
}

static bool add(sb_sound_t *s, const sb_sound_part_t *p)
{
    if (s == NULL || s->count >= SB_SOUND_MAX_PARTS) {
        return false;
    }
    s->part[s->count++] = *p;
    return true;
}

bool sb_sound_add_tone(sb_sound_t *s, uint16_t hz, uint16_t ms)
{
    sb_sound_part_t p = { .pcm = NULL, .samples = (uint32_t)ms * SB_SOUND_RATE / 1000u, .hz = hz };

    if (hz == 0u || hz > SB_SOUND_RATE / 4u || p.samples == 0u) {
        return false;
    }
    return add(s, &p);
}

bool sb_sound_add_gap(sb_sound_t *s, uint16_t ms)
{
    sb_sound_part_t p = { .pcm = NULL, .samples = (uint32_t)ms * SB_SOUND_RATE / 1000u, .hz = 0 };

    return p.samples > 0u && add(s, &p);
}

bool sb_sound_add_clip(sb_sound_t *s, const uint8_t *pcm, uint32_t bytes)
{
    sb_sound_part_t p = { .pcm = pcm, .samples = bytes / 2u, .hz = 0 };

    return pcm != NULL && p.samples > 0u && add(s, &p);
}

bool sb_sound_add_signal(sb_sound_t *s, sb_sound_signal_t signal)
{
    /* Each one has its own shape, so they can be told apart without words. */
    static const struct {
        uint16_t hz[4];
        uint16_t ms;
    } shapes[] = {
        [SB_SOUND_PAID] = { { 880, 1175, 1760, 0 }, 110 },   /* up */
        [SB_SOUND_LATE] = { { 1175, 880, 1175, 880 }, 140 }, /* two-note, repeated */
        [SB_SOUND_ALERT] = { { 440, 330, 440, 330 }, 220 },  /* low */
        [SB_SOUND_NOTICE] = { { 1319, 0, 0, 0 }, 90 },       /* one short note */
    };
    size_t i;

    if ((unsigned)signal >= sizeof shapes / sizeof shapes[0]) {
        return false;
    }
    for (i = 0; i < 4u && shapes[signal].hz[i] != 0u; i++) {
        if (!sb_sound_add_tone(s, shapes[signal].hz[i], shapes[signal].ms) ||
            !sb_sound_add_gap(s, 30u)) {
            return false;
        }
    }
    return true;
}

int32_t sb_sound_gain_q15(uint8_t volume_pct, uint8_t cap_pct, uint8_t ceiling_pct)
{
    uint8_t pct = volume_pct < cap_pct ? volume_pct : cap_pct;

    if (pct > 100u) {
        pct = 100u;
    }
    if (ceiling_pct > 100u) {
        ceiling_pct = 100u;
    }
    return (int32_t)pct * ceiling_pct * 32768 / 10000;
}

/* The next sample of a part, before the volume. */
static int32_t sample_of(const sb_sound_part_t *p, uint32_t at)
{
    uint32_t edge;
    int32_t v;

    if (p->pcm != NULL) {
        return (int16_t)(uint16_t)(p->pcm[2u * at] | ((uint32_t)p->pcm[2u * at + 1u] << 8));
    }
    if (p->hz == 0u) {
        return 0;
    }
    v = sine((uint32_t)(((uint64_t)at * p->hz * UINT64_C(4294967296)) / SB_SOUND_RATE));
    v = v * (int32_t)SB_SOUND_TONE_PCT / 100;
    /* Short ramps at both ends: no click. */
    edge = at < p->samples - 1u - at ? at : p->samples - 1u - at;
    if (edge < SB_SOUND_RAMP_SAMPLES) {
        v = v * (int32_t)edge / (int32_t)SB_SOUND_RAMP_SAMPLES;
    }
    return v;
}

size_t sb_sound_fill(sb_sound_t *s, int16_t *out, size_t samples, int32_t gain_q15)
{
    size_t n = 0;

    if (s == NULL || out == NULL) {
        return 0;
    }
    if (gain_q15 < 0) {
        gain_q15 = 0;
    } else if (gain_q15 > 32768) {
        gain_q15 = 32768;
    }
    while (n < samples && s->now < s->count) {
        const sb_sound_part_t *p = &s->part[s->now];

        out[n++] = (int16_t)(((int64_t)sample_of(p, s->at) * gain_q15) / 32768);
        if (++s->at >= p->samples) {
            s->at = 0;
            s->now++;
        }
    }
    return n;
}

bool sb_sound_finished(const sb_sound_t *s)
{
    return s == NULL || s->now >= s->count;
}

void sb_sound_rewind(sb_sound_t *s)
{
    if (s != NULL) {
        s->now = 0;
        s->at = 0;
    }
}
