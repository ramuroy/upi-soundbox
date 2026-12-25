/*
 * fuzz_flash.c - targets that read bytes from flash:
 *
 *   pack     a voice pack (sb_voicepack), and playing what is in it
 *            (sb_sound). The hash is put right again in most cases, so that a
 *            changed pack gets past it: the reader must not lean on the hash.
 *   update   the stored strings of an update, then offers, failures, restarts
 *            and roll-backs in any order (sb_update)
 *   menu     the stored volume and language, then keys (sb_menu)
 */
#include "fuzz.h"

#include "sb_menu.h"
#include "sb_sound.h"
#include "sb_update.h"
#include "sb_voice.h"
#include "sb_voicepack.h"
#include "voice_test_pack.h"

#include <stdlib.h>
#include <string.h>

/* ---- pack ------------------------------------------------------------ */

#define PACK_AS_IS 0x01u  /* leave the hash wrong */
#define PACK_RESIZE 0x02u /* make "total size" and "data length" add up */

static void play(const uint8_t *pcm, uint32_t bytes, uint8_t gain)
{
    static sb_sound_t s;
    static int16_t out[64];
    size_t n;
    size_t total = 0;

    sb_sound_clear(&s);
    FZ_CHECK(sb_sound_add_clip(&s, pcm, bytes), "a clip of %u bytes was refused",
             (unsigned)bytes);
    do {
        n = sb_sound_fill(&s, out, 64, sb_sound_gain_q15(gain, 100, 80));
        total += n;
    } while (n == 64u);
    FZ_CHECK(total == bytes / 2u, "%zu samples from %u bytes", total, (unsigned)bytes);
}

static void check_open_pack(const sb_voicepack_t *p, const uint8_t *buf, size_t len)
{
    static const char *const keys[] = { "label", "voice", "licence", "placeholder", "tool", "x",
                                        "=", "" };
    sb_clip_id_t missing[8];
    uint32_t i;
    uint32_t sum = 0;
    uint32_t last = 0;
    size_t k;

    FZ_CHECK(p->base == buf && p->total_size <= len && p->clip_count >= 1u, "the pack's place");
    for (i = 0; i < p->clip_count; i++) {
        sb_clip_id_t id = 0;
        const uint8_t *pcm = NULL;
        const uint8_t *found = NULL;
        uint32_t bytes = 0;
        uint32_t again = 0;

        FZ_CHECK(sb_voicepack_entry(p, i, &id, &pcm, &bytes), "entry %u", (unsigned)i);
        FZ_CHECK(id > last, "clip %u after clip %u", (unsigned)id, (unsigned)last);
        FZ_CHECK(pcm >= buf + SB_VOICEPACK_HEADER_SIZE && bytes >= 2u && bytes % 2u == 0u &&
                     bytes <= len && pcm + bytes <= buf + len - SB_VOICEPACK_HASH_SIZE,
                 "clip %u is not inside the pack", (unsigned)id);
        FZ_CHECK(sb_voicepack_find(p, id, &found, &again) && found == pcm && again == bytes,
                 "clip %u is not found", (unsigned)id);
        last = id;
        sum += bytes;
        if (i < 4u) {
            play(pcm, bytes, (uint8_t)(i * 40u));
        }
    }
    FZ_CHECK(sum == p->data_length, "the clips do not cover the data");
    FZ_CHECK(!sb_voicepack_entry(p, p->clip_count, NULL, NULL, NULL), "one entry too many");
    for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        size_t cap = 1u + 7u * k;
        char *out = malloc(cap);

        if (out == NULL) {
            return;
        }
        if (sb_voicepack_meta_get(p, keys[k], out, cap)) {
            FZ_CHECK(fz_strnlen(out, cap) < cap, "a value without an end");
            fz_say("%s=%s", keys[k], out);
        } else {
            FZ_CHECK(out[0] == '\0', "a value was left behind");
        }
        free(out);
    }
    k = sb_voicepack_missing(p, SB_LANG_EN, missing, 8);
    FZ_CHECK(k <= SB_VOICE_CLIP_COUNT_EN, "%zu clips missing", k);
    if (k > 0u) {
        FZ_CHECK(!sb_voicepack_find(p, missing[0], NULL, NULL), "it is there");
    }
    k = sb_voicepack_missing(p, SB_LANG_HI, NULL, 0);
    FZ_CHECK(k <= SB_VOICE_CLIP_COUNT_HI, "%zu clips missing", k);
}

static void run_pack(const uint8_t *data, size_t len)
{
    sb_voicepack_t p;
    uint8_t *buf;
    size_t n;
    size_t total;
    uint8_t how;

    if (len < 1u) {
        return;
    }
    how = data[0];
    n = len - 1u;
    buf = fz_exact(data + 1, n);
    if ((how & PACK_RESIZE) != 0u && n >= SB_VOICEPACK_MIN_SIZE) {
        uint64_t rest = SB_VOICEPACK_HEADER_SIZE + SB_VOICEPACK_HASH_SIZE +
                        (uint64_t)vtp_get32(buf + 24) * SB_VOICEPACK_INDEX_ENTRY_SIZE +
                        (((uint64_t)vtp_get32(buf + 28) + 3u) & ~UINT64_C(3));

        if (rest < n) {
            vtp_put32(buf + 8, (uint32_t)n);
            vtp_put32(buf + 32, (uint32_t)(n - rest));
        }
    }
    total = n >= SB_VOICEPACK_MIN_SIZE ? vtp_get32(buf + 8) : 0u;
    if ((how & PACK_AS_IS) == 0u && total >= SB_VOICEPACK_HASH_SIZE && total <= n) {
        vtp_rehash(buf, total);
    }
    memset(&p, 0x5A, sizeof p);
    if (sb_voicepack_open(&p, buf, n, vtp_sha, NULL) == SB_VOICEPACK_OK) {
        check_open_pack(&p, buf, n);
    } else {
        FZ_CHECK(p.base == NULL && p.clip_count == 0u, "a refused pack is half open");
        FZ_CHECK(!sb_voicepack_find(&p, SB_CLIP_EN_1, NULL, NULL) &&
                     !sb_voicepack_is_placeholder(&p),
                 "a refused pack gives clips");
    }
    /* The pack is accepted only if the hash is computed and right. */
    FZ_CHECK(sb_voicepack_open(&p, buf, n, vtp_sha_broken, NULL) != SB_VOICEPACK_OK,
             "a hash that could not be computed was accepted");
    free(buf);
}

static void seed_pack(void)
{
    static const uint8_t pcm[64] = { 0xFF, 0x7F, 0x00, 0x80, 1, 2, 3, 4 };
    static uint8_t out[1400];
    vtp_clip_t clips[40];
    uint32_t i;
    size_t n;

    for (i = 0; i < 40u; i++) {
        clips[i].id = i < 20u ? 257u + i : 1005u + i;
        clips[i].pcm = pcm;
        clips[i].len = 2u + 2u * (i % 8u);
    }
    out[0] = 0;
    n = vtp_build(out + 1, sizeof out - 1u, clips, 1, NULL, 0, 1);
    fz_seed(out, n + 1u);
    n = vtp_build(out + 1, sizeof out - 1u, clips, 3,
                  "label=placeholder-1\nvoice=test\nlicence=none\nplaceholder=yes\n", 1, 7);
    fz_seed(out, n + 1u);
    out[0] = PACK_RESIZE;
    n = vtp_build(out + 1, sizeof out - 1u, clips, 40, "label=\xE2\x82\xB9\n", 1, 2);
    fz_seed(out, n + 1u);
    out[0] = PACK_AS_IS;
    fz_seed(out, n + 1u);
}

#ifndef FUZZ_WITHOUT_UPDATE
/* ---- update ---------------------------------------------------------- */

typedef struct {
    sb_update_t u;
    sb_ms_t now;
    uint64_t clock; /* Unix time at now = 0; 0: not set */
    /* What a caller would have in flash. */
    char running[SB_UPDATE_VERSION_SIZE];
    char trying[SB_UPDATE_VERSION_SIZE];
    char refused[SB_UPDATE_VERSION_SIZE];
    /* What this test knows by itself. */
    bool confirmed;   /* since the last offer or restart */
    unsigned starts;  /* of this offer since it came or was confirmed */
    sb_ms_t wait_until;
} upd_t;

static const char *const VERSIONS[] = { "1.0.0", "1.0.1", "1.0.2", "", "2.0.0-rc1+build.7",
                                        "01234567890123456789012345678901",
                                        "012345678901234567890123456789012", "1.0.\x01",
                                        "\xE2\x82\xB9" };

static void check_update(const upd_t *t)
{
    const sb_update_t *u = &t->u;

    FZ_CHECK(fz_strnlen(u->running, SB_UPDATE_VERSION_SIZE) < SB_UPDATE_VERSION_SIZE &&
                 fz_strnlen(u->trying, SB_UPDATE_VERSION_SIZE) < SB_UPDATE_VERSION_SIZE &&
                 fz_strnlen(u->refused, SB_UPDATE_VERSION_SIZE) < SB_UPDATE_VERSION_SIZE &&
                 fz_strnlen(u->result_version, SB_UPDATE_VERSION_SIZE) < SB_UPDATE_VERSION_SIZE,
             "a version without an end");
    FZ_CHECK(u->tries <= SB_UPDATE_TRIES, "%u tries", (unsigned)u->tries);
    if (u->have_offer) {
        FZ_CHECK(strcmp(u->offer.version, u->running) != 0, "the running version is offered");
        FZ_CHECK(strncmp(u->offer.url, "https://", 8) == 0 && u->offer.size > 0u &&
                     u->offer.size <= u->slot_size,
                 "an offer that cannot be installed");
    }
    if (u->have_result) {
        FZ_CHECK(u->result_detail != NULL && strlen(u->result_detail) <= 64u, "no detail");
    }
}

static void store(upd_t *t)
{
    strcpy(t->trying, t->u.trying);
    strcpy(t->refused, t->u.refused);
}

/* A restart, into the image that was installed or into the old one. */
static void restart_update(upd_t *t, bool into_new, bool on_trial)
{
    char tried[SB_UPDATE_VERSION_SIZE];

    strcpy(tried, t->trying);
    if (into_new && t->trying[0] != '\0') {
        strcpy(t->running, t->trying);
    }
    fz_say("restart: running \"%s\", trying \"%s\", refused \"%s\", trial %d", t->running,
           t->trying, t->refused, (int)on_trial);
    if (sb_update_init(&t->u, t->running, t->trying, t->refused, on_trial, 2000000, t->now)) {
        store(t);
    }
    t->confirmed = false;
    t->starts = 0;
    t->wait_until = 0;
    if (tried[0] != '\0' && strcmp(tried, t->running) != 0) {
        FZ_CHECK(t->u.have_result && !t->u.result_ok && strcmp(t->refused, tried) == 0,
                 "a roll-back of \"%s\" was not noticed", tried);
    }
}

static bool offer(upd_t *t, const char *version, uint8_t hash, uint32_t size, const char *url)
{
    uint8_t sha[32];
    bool same = t->u.have_offer && strcmp(t->u.offer.version, version) == 0 &&
                t->u.offer.sha256[0] == hash;
    bool kept;

    memset(sha, hash, sizeof sha);
    kept = sb_update_on_offer(&t->u, version, url, sha, size);
    fz_say("offer \"%s\" size %u: %s", version, (unsigned)size, kept ? "kept" : "not kept");
    if (kept) {
        FZ_CHECK(strcmp(version, t->running) != 0, "the running version was kept");
        FZ_CHECK(strcmp(version, t->refused) != 0, "the refused version was kept");
        if (!same) {
            t->confirmed = false;
            t->starts = 0;
            t->wait_until = 0;
        }
    }
    return kept;
}

static bool quiet_hour_here(uint64_t unix_time)
{
    /* 03:00 to 04:00 in India is 21:30 to 22:30 UTC. */
    uint64_t s = unix_time % 86400u;

    return unix_time != 0u && s >= 77400u && s < 81000u;
}

static void start(upd_t *t, bool idle, sb_ms_t idle_for)
{
    sb_ms_t since = t->now > idle_for ? t->now - idle_for : 0u;
    uint64_t clock = t->clock == 0u ? 0u : t->clock + t->now / 1000u;
    bool was_busy = t->u.busy;

    if (!sb_update_start_now(&t->u, idle, since, clock, t->now)) {
        return;
    }
    fz_say("start of \"%s\" at %llu", t->u.offer.version, (unsigned long long)t->now);
    FZ_CHECK(!was_busy && idle && t->u.have_offer && !t->u.on_trial, "started when it may not");
    FZ_CHECK(t->confirmed || (quiet_hour_here(clock) && t->now - since >= SB_UPDATE_IDLE_MS),
             "started without being asked, not in the quiet hour");
    FZ_CHECK(t->now >= t->wait_until, "tried again before an hour was over");
    t->starts++;
    FZ_CHECK(t->starts <= SB_UPDATE_TRIES, "try number %u", t->starts);
}

static void run_update(const uint8_t *data, size_t len)
{
    static upd_t t;
    static char url[600];
    fz_in_t in = { data, len, 0 };
    char odd[3][80];
    size_t i;

    memset(&t, 0, sizeof t);
    t.now = fz_u32(&in);
    t.clock = fz_chance(&in, 70) ? 1798156800u + fz_u16(&in) * 60u : 0u;
    /* First, whatever the flash may hold. */
    for (i = 0; i < 3u; i++) {
        size_t n = fz_take(&in, odd[i], fz_below(&in, 48));

        odd[i][n] = '\0';
    }
    (void)sb_update_init(&t.u, odd[0], odd[1], odd[2], fz_chance(&in, 50), 2000000, t.now);
    check_update(&t);
    /* Then a device whose flash holds what this code wrote. */
    strcpy(t.running, "1.0.0");
    restart_update(&t, false, false);
    while (!fz_end(&in)) {
        const char *v = VERSIONS[fz_below(&in, sizeof VERSIONS / sizeof VERSIONS[0])];

        switch (fz_below(&in, 12)) {
        case 0:
        case 1: (void)offer(&t, v, (uint8_t)(1u + fz_below(&in, 2)), 1000, "https://a/b"); break;
        case 2: { /* an address on a limit, or a size */
            size_t n = 505u + fz_below(&in, 12);

            memset(url, 'u', sizeof url);
            memcpy(url, "https://", 8);
            url[n] = '\0';
            (void)offer(&t, v, 3, fz_chance(&in, 50) ? fz_u32(&in) : 2000000u, url);
            break;
        }
        case 3:
            sb_update_confirm(&t.u);
            if (t.u.confirmed) {
                t.confirmed = true;
                t.starts = 0;
                t.wait_until = 0;
            }
            break;
        case 4:
        case 5: start(&t, fz_chance(&in, 90), (sb_ms_t)fz_u8(&in) * 10000u); break;
        case 6:
            if (t.u.busy) {
                sb_update_on_failed(&t.u, "no space", t.now);
                t.wait_until = t.now + SB_UPDATE_RETRY_MS;
                if (t.starts >= SB_UPDATE_TRIES) {
                    FZ_CHECK(t.u.have_result && !t.u.result_ok, "three failures, not reported");
                    t.confirmed = false;
                }
            }
            break;
        case 7:
            if (t.u.busy) {
                sb_update_on_installed(&t.u);
                store(&t);
                restart_update(&t, fz_chance(&in, 80), true);
            }
            break;
        case 8: restart_update(&t, false, false); break;
        case 9:
            if (t.u.on_trial && fz_chance(&in, 50)) { /* rolled back */
                t.now += SB_UPDATE_TRIAL_MS;
                FZ_CHECK(sb_update_trial_over(&t.u, t.now), "the trial does not end");
                strcpy(t.running, "1.0.0");
                restart_update(&t, false, false);
            } else {
                bool trial = t.u.on_trial;

                FZ_CHECK(sb_update_on_ready(&t.u) == trial, "confirm or not?");
                FZ_CHECK(!sb_update_trial_over(&t.u, UINT64_MAX), "a trial after \"ready\"");
            }
            break;
        case 10:
            if (t.u.have_result && sb_update_result_sent(&t.u)) {
                store(&t);
            }
            break;
        default: t.now += (sb_ms_t)fz_u16(&in) * 100u; break;
        }
        check_update(&t);
    }
    /* From every state, the next good version can be installed. */
    if (t.u.on_trial) {
        (void)sb_update_on_ready(&t.u);
    }
    if (t.u.busy) {
        sb_update_on_failed(&t.u, "stopped", t.now);
    }
    FZ_CHECK(offer(&t, "9.9.9", 9, 1, "https://a/b"), "a new version is not accepted any more");
    sb_update_confirm(&t.u);
    FZ_CHECK(sb_update_start_now(&t.u, true, t.now, 0, t.now), "a new version does not start");
}

#endif /* FUZZ_WITHOUT_UPDATE */

/* ---- menu ------------------------------------------------------------ */

static void check_menu(const sb_menu_t *m)
{
    FZ_CHECK(m->volume_pct >= SB_MENU_VOLUME_MIN && m->volume_pct <= SB_MENU_VOLUME_MAX,
             "volume %u", (unsigned)m->volume_pct);
    FZ_CHECK((unsigned)m->lang < (unsigned)SB_MENU_LANG_COUNT, "language %d", (int)m->lang);
    FZ_CHECK((unsigned)m->page <= (unsigned)SB_MENU_UPDATE, "page %d", (int)m->page);
    FZ_CHECK((unsigned)sb_menu_lang_mode(m, SB_LANG_MODE_HI) <= (unsigned)SB_LANG_MODE_EN_HI,
             "language to speak");
    FZ_CHECK(sb_menu_lang_text(m->lang)[0] != '\0', "a language without a name");
}

static void run_menu(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    sb_menu_t m;
    sb_ms_t now = 0;
    sb_ms_t last_key = 0;
    sb_menu_do_t what;
    uint8_t before;

    memset(&m, 0x5A, sizeof m);
    before = fz_u8(&in);
    sb_menu_init(&m, before, fz_u8(&in));
    check_menu(&m);
    while (!fz_end(&in)) {
        now += (sb_ms_t)fz_u8(&in) * 40u;
        before = m.volume_pct;
        if (now - last_key < SB_MENU_IDLE_MS && sb_menu_is_open(&m)) {
            FZ_CHECK(sb_menu_tick(&m, now) == SB_MENU_DO_NOTHING, "the menu closed too early");
        } else {
            (void)sb_menu_tick(&m, now);
            FZ_CHECK(!sb_menu_is_open(&m), "the menu stays open");
        }
        switch (fz_below(&in, 8)) {
        case 0:
            sb_menu_open(&m, now);
            last_key = now;
            break;
        case 1: m.update_ready = !m.update_ready; break;
        case 2: sb_menu_close(&m); break;
        default: {
            sb_key_t key = (sb_key_t)fz_below(&in, SB_KEY_COUNT);
            bool open = sb_menu_is_open(&m);

            what = sb_menu_on_key(&m, key, now);
            fz_say("%llu key %d: do %d, page %d", (unsigned long long)now, (int)key, (int)what,
                   (int)m.page);
            FZ_CHECK(open || what == SB_MENU_DO_NOTHING, "a closed menu took a key");
            FZ_CHECK(what != SB_MENU_DO_UPDATE || m.update_ready, "no update to install");
            FZ_CHECK((what != SB_MENU_DO_SETUP && what != SB_MENU_DO_UPDATE &&
                      what != SB_MENU_DO_CLOSE) ||
                         !sb_menu_is_open(&m),
                     "the menu should have closed");
            FZ_CHECK(before == m.volume_pct || what == SB_MENU_DO_VOLUME, "a silent change");
            if (open && key != SB_KEY_NONE) {
                last_key = now;
            }
            break;
        }
        }
        check_menu(&m);
    }
    (void)sb_menu_tick(&m, now + SB_MENU_IDLE_MS);
    FZ_CHECK(!sb_menu_is_open(&m), "the menu hides the amount screen for ever");
}

/* ---- the table ------------------------------------------------------- */

const fz_target_t fz_flash_targets[] = {
    { "pack", "a voice pack and playing its clips", FZ_BYTES, 1500, seed_pack, run_pack },
#ifndef FUZZ_WITHOUT_UPDATE
    { "update", "stored strings and the life of an update", FZ_BYTES, 400, NULL, run_update },
#endif
    { "menu", "stored volume and language, then keys", FZ_BYTES, 300, NULL, run_menu },
    { NULL, NULL, FZ_BYTES, 0, NULL, NULL }
};
