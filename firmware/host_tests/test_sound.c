/* test_sound.c - the samples the speaker gets. */
#include "sb_sound.h"
#include "sb_test.h"
#include "sb_voice.h"

#include <math.h>
#include <stdlib.h>

static sb_sound_t s;
static int16_t out[SB_SOUND_RATE * 4u];

SB_TEST(tone_is_a_sine_of_the_right_pitch)
{
    static const uint16_t notes[] = { 330, 440, 880, 1175, 1319, 1760, 4000 };
    size_t k;

    for (k = 0; k < sizeof notes / sizeof notes[0]; k++) {
        size_t n;
        size_t i;
        double worst = 0;

        sb_sound_clear(&s);
        SB_CHECK(sb_sound_add_tone(&s, notes[k], 200));
        n = sb_sound_fill(&s, out, sizeof out / sizeof out[0], 32768);
        SB_CHECK_EQ_U(n, 3200);
        for (i = SB_SOUND_RAMP_SAMPLES; i < n - SB_SOUND_RAMP_SAMPLES - 1u; i++) {
            double want = 16383.5 * sin(6.283185307179586 * notes[k] * (double)i / 16000.0);
            double err = fabs(want - out[i]);

            worst = err > worst ? err : worst;
        }
        /* 64 steps to a quarter turn, joined by lines: under 0.1 % of full scale. */
        SB_CHECK(worst < 32.0);
        /* No click: it starts and ends at nothing. */
        SB_CHECK_EQ_I(out[0], 0);
        SB_CHECK_EQ_I(out[n - 1u], 0);
        SB_CHECK(abs(out[1]) < 300 && abs(out[n - 2u]) < 300);
    }
}

SB_TEST(clip_comes_out_sample_for_sample)
{
    uint8_t pcm[202];
    size_t i;

    for (i = 0; i < sizeof pcm; i++) {
        pcm[i] = (uint8_t)(i * 37u);
    }
    sb_sound_clear(&s);
    SB_CHECK(sb_sound_add_clip(&s, pcm, sizeof pcm));
    SB_CHECK(sb_sound_add_gap(&s, 10));
    SB_CHECK(sb_sound_add_clip(&s, pcm + 1, 200)); /* any address, odd ones too */
    SB_CHECK_EQ_U(sb_sound_fill(&s, out, 7, 32768), 7); /* any block size */
    SB_CHECK_EQ_U(sb_sound_fill(&s, out + 7, 1000, 32768), 101 + 160 + 100 - 7);
    SB_CHECK(sb_sound_finished(&s));
    SB_CHECK_EQ_U(sb_sound_fill(&s, out + 400, 10, 32768), 0);
    for (i = 0; i < 101u; i++) {
        SB_CHECK_EQ_I(out[i], (int16_t)(uint16_t)(pcm[2u * i] | (pcm[2u * i + 1u] << 8)));
    }
    for (i = 101; i < 261u; i++) {
        SB_CHECK_EQ_I(out[i], 0);
    }
    for (i = 0; i < 100u; i++) {
        SB_CHECK_EQ_I(out[261u + i], (int16_t)(uint16_t)(pcm[2u * i + 1u] | (pcm[2u * i + 2u] << 8)));
    }
}

SB_TEST(volume_and_cap)
{
    static const uint8_t loudest[4] = { 0x00, 0x80, 0xFF, 0x7F }; /* -32768, 32767 */

    SB_CHECK_EQ_I(sb_sound_gain_q15(100, 100, 100), 32768);
    SB_CHECK_EQ_I(sb_sound_gain_q15(80, 40, 100), 13107);
    SB_CHECK_EQ_I(sb_sound_gain_q15(30, 40, 100), 9830);
    SB_CHECK_EQ_I(sb_sound_gain_q15(0, 100, 100), 0);
    SB_CHECK_EQ_I(sb_sound_gain_q15(255, 255, 255), 32768);
    SB_CHECK_EQ_I(sb_sound_gain_q15(100, 100, 58), 19005);
    SB_CHECK_EQ_I(sb_sound_gain_q15(100, 40, 58), 7602);

    sb_sound_clear(&s);
    (void)sb_sound_add_clip(&s, loudest, 4);
    (void)sb_sound_add_clip(&s, loudest, 4);
    (void)sb_sound_add_clip(&s, loudest, 4);
    SB_CHECK_EQ_U(sb_sound_fill(&s, out, 2, 32768), 2);
    SB_CHECK_EQ_I(out[0], -32768);
    SB_CHECK_EQ_I(out[1], 32767);
    /* The gain may change in the middle of a sound, and is itself limited. */
    SB_CHECK_EQ_U(sb_sound_fill(&s, out, 2, 1 << 20), 2);
    SB_CHECK_EQ_I(out[0], -32768);
    SB_CHECK_EQ_I(out[1], 32767);
    SB_CHECK_EQ_U(sb_sound_fill(&s, out, 1, 16384), 1);
    SB_CHECK_EQ_I(out[0], -16384);
    SB_CHECK_EQ_U(sb_sound_fill(&s, out, 1, -5), 1);
    SB_CHECK_EQ_I(out[0], 0);
}

SB_TEST(signals_differ)
{
    uint32_t sum[4] = { 0 };
    size_t i;
    size_t j;

    for (i = 0; i < 4u; i++) {
        size_t n;

        sb_sound_clear(&s);
        SB_CHECK(sb_sound_add_signal(&s, (sb_sound_signal_t)i));
        n = sb_sound_fill(&s, out, sizeof out / sizeof out[0], 32768);
        SB_CHECK(n > 1000u && n < sizeof out / sizeof out[0]);
        for (j = 0; j < n; j++) {
            sum[i] = sum[i] * 31u + (uint16_t)out[j];
        }
    }
    for (i = 0; i < 4u; i++) {
        for (j = i + 1u; j < 4u; j++) {
            SB_CHECK(sum[i] != sum[j]);
        }
    }
    SB_CHECK(!sb_sound_add_signal(&s, (sb_sound_signal_t)4));
}

SB_TEST(longest_announcement_fits)
{
    static const uint8_t two[2] = { 1, 0 };
    size_t i;

    sb_sound_clear(&s);
    SB_CHECK(sb_sound_add_signal(&s, SB_SOUND_ALERT));
    for (i = 0; i < SB_VOICE_ANNOUNCE_MAX_CLIPS; i++) {
        SB_CHECK(i == 0u || sb_sound_add_gap(&s, 40));
        SB_CHECK(sb_sound_add_clip(&s, two, 2));
    }
    /* Beyond the end nothing is added and nothing is written. */
    while (s.count < SB_SOUND_MAX_PARTS) {
        SB_CHECK(sb_sound_add_gap(&s, 1));
    }
    SB_CHECK(!sb_sound_add_gap(&s, 1));
    SB_CHECK(!sb_sound_add_clip(&s, two, 2));
    SB_CHECK(!sb_sound_add_tone(&s, 440, 10));
    SB_CHECK_EQ_U(s.count, SB_SOUND_MAX_PARTS);
}

/* The speaker starts a sound again when the supply gets weaker. */
SB_TEST(rewind_gives_the_same_samples_again)
{
    static const uint8_t clip[8] = { 1, 0, 2, 0, 3, 0, 4, 0 };
    static int16_t again[40000];
    size_t n;
    size_t part;

    sb_sound_clear(&s);
    SB_CHECK(sb_sound_add_tone(&s, 880, 20));
    SB_CHECK(sb_sound_add_clip(&s, clip, sizeof clip));
    SB_CHECK(sb_sound_add_gap(&s, 5));
    n = sb_sound_fill(&s, out, sizeof out / sizeof out[0], 32768);
    SB_CHECK(sb_sound_finished(&s));
    for (part = 0; part < n; part += 97u) {
        sb_sound_rewind(&s);
        (void)sb_sound_fill(&s, again, part, 32768);
        sb_sound_rewind(&s);
        SB_CHECK_EQ_U(sb_sound_fill(&s, again, n + 10u, 32768), n);
        SB_CHECK(memcmp(out, again, n * sizeof out[0]) == 0);
    }
}

SB_TEST(bad_arguments)
{
    static const uint8_t two[2] = { 1, 0 };

    sb_sound_clear(&s);
    SB_CHECK(!sb_sound_add_tone(&s, 0, 10));
    SB_CHECK(!sb_sound_add_tone(&s, 4001, 10));
    SB_CHECK(!sb_sound_add_tone(&s, 440, 0));
    SB_CHECK(!sb_sound_add_gap(&s, 0));
    SB_CHECK(!sb_sound_add_clip(&s, NULL, 2));
    SB_CHECK(!sb_sound_add_clip(&s, two, 1));
    SB_CHECK_EQ_U(s.count, 0);
    SB_CHECK(sb_sound_finished(&s));
    SB_CHECK_EQ_U(sb_sound_fill(&s, NULL, 5, 1), 0);
    SB_CHECK_EQ_U(sb_sound_fill(NULL, out, 5, 1), 0);
    SB_CHECK(sb_sound_finished(NULL));
}

int main(void)
{
    sb_test_begin("sound");
    SB_RUN(tone_is_a_sine_of_the_right_pitch);
    SB_RUN(clip_comes_out_sample_for_sample);
    SB_RUN(volume_and_cap);
    SB_RUN(signals_differ);
    SB_RUN(longest_announcement_fits);
    SB_RUN(rewind_gives_the_same_samples_again);
    SB_RUN(bad_arguments);
    return sb_test_end();
}
