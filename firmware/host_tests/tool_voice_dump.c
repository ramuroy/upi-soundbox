/*
 * tool_voice_dump.c - a helper program for py/test_voicepack.py. Host only.
 *
 *   tool_voice_dump table              the C clip table as TAB-separated rows
 *                                      (id, stem, lang, text, transliteration)
 *   tool_voice_dump check PACK         open a pack file with the C reader and
 *                                      print what it found
 *   tool_voice_dump make OUT           write a small pack with the C test
 *                                      writer, for the Python tool to verify
 *   tool_voice_dump say KIND MODE PAISE   the clip list of an announcement
 *                                      (KIND 0..7, MODE en|hi|en+hi)
 */
#include "sb_voice.h"
#include "sb_voicepack.h"
#include "test_sha256.h"
#include "voice_test_pack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmd_table(void)
{
    size_t i;

    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        const sb_voice_clip_t *c = &sb_voice_clips[i];
        printf("%u\t%s\t%s\t%s\t%s\n", (unsigned)c->id, c->stem,
               c->lang == SB_LANG_EN ? "en" : "hi", c->text, c->translit);
    }
    return 0;
}

static int cmd_check(const char *path)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long size;
    sb_voicepack_t pack;
    sb_voicepack_status_t st;
    char label[256];
    uint32_t i;

    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return 2;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) {
        fclose(f);
        return 2;
    }
    buf = malloc((size_t)size + 1u);
    if (buf == NULL || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "cannot read %s\n", path);
        fclose(f);
        free(buf);
        return 2;
    }
    fclose(f);
    st = sb_voicepack_open(&pack, buf, (size_t)size, vtp_sha, NULL);
    printf("status\t%s\n", vtp_status_name(st));
    if (st != SB_VOICEPACK_OK) {
        free(buf);
        return 1;
    }
    printf("total_size\t%u\n", (unsigned)pack.total_size);
    printf("clip_count\t%u\n", (unsigned)pack.clip_count);
    printf("pack_version\t%u\n", (unsigned)pack.pack_version);
    printf("flags\t%u\n", (unsigned)pack.flags);
    printf("placeholder\t%d\n", sb_voicepack_is_placeholder(&pack) ? 1 : 0);
    printf("label\t%s\n",
           sb_voicepack_meta_get(&pack, "label", label, sizeof label) ? label : "");
    printf("missing_en\t%zu\n", sb_voicepack_missing(&pack, SB_LANG_EN, NULL, 0));
    printf("missing_hi\t%zu\n", sb_voicepack_missing(&pack, SB_LANG_HI, NULL, 0));
    for (i = 0; i < pack.clip_count; i++) {
        sb_clip_id_t id;
        const uint8_t *pcm;
        uint32_t bytes;
        uint8_t digest[32];
        char hex[65];

        if (!sb_voicepack_entry(&pack, i, &id, &pcm, &bytes)) {
            free(buf);
            return 2;
        }
        test_sha256(pcm, bytes, digest);
        test_hex(digest, 32, hex);
        printf("clip\t%u\t%u\t%s\n", (unsigned)id, (unsigned)bytes, hex);
    }
    free(buf);
    return 0;
}

static int cmd_make(const char *path)
{
    /* Three clips with a known pattern: sample k of clip c is c * 1000 + k. */
    static uint8_t pcm[3][64];
    static uint8_t out[1024];
    vtp_clip_t clips[3];
    size_t total;
    FILE *f;
    unsigned c, k;

    for (c = 0; c < 3; c++) {
        unsigned samples = 8u + c * 12u;
        for (k = 0; k < samples; k++) {
            unsigned v = c * 1000u + k;
            pcm[c][2u * k] = (uint8_t)(v & 0xFFu);
            pcm[c][2u * k + 1u] = (uint8_t)(v >> 8);
        }
        clips[c].pcm = pcm[c];
        clips[c].len = samples * 2u;
    }
    clips[0].id = SB_CLIP_EN_1;
    clips[1].id = SB_CLIP_EN_RUPEE;
    clips[2].id = SB_CLIP_HI_25;
    total = vtp_build(out, sizeof out, clips, 3, "label=made by the C test writer\nx=1\n", 0, 42);
    f = fopen(path, "wb");
    if (total == 0 || f == NULL || fwrite(out, 1, total, f) != total) {
        fprintf(stderr, "cannot write %s\n", path);
        if (f != NULL) {
            fclose(f);
        }
        return 2;
    }
    fclose(f);
    return 0;
}

static int cmd_say(const char *kind_s, const char *mode_s, const char *paise_s)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;
    size_t i;
    sb_lang_mode_t mode = SB_LANG_MODE_EN;
    sb_voice_status_t st;

    if (strcmp(mode_s, "hi") == 0) {
        mode = SB_LANG_MODE_HI;
    } else if (strcmp(mode_s, "en+hi") == 0) {
        mode = SB_LANG_MODE_EN_HI;
    } else if (strcmp(mode_s, "en") != 0) {
        return 2;
    }
    st = sb_voice_announce((sb_voice_kind_t)atoi(kind_s), mode, strtoull(paise_s, NULL, 10), ids,
                           SB_VOICE_ANNOUNCE_MAX_CLIPS, &n);
    if (st != SB_VOICE_OK) {
        printf("error\t%d\n", (int)st);
        return 1;
    }
    for (i = 0; i < n; i++) {
        const sb_voice_clip_t *c = sb_voice_clip_find(ids[i]);
        printf("%u\t%s\t%s\n", (unsigned)ids[i], c ? c->stem : "?", c ? c->translit : "?");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "table") == 0) {
        return cmd_table();
    }
    if (argc == 3 && strcmp(argv[1], "check") == 0) {
        return cmd_check(argv[2]);
    }
    if (argc == 3 && strcmp(argv[1], "make") == 0) {
        return cmd_make(argv[2]);
    }
    if (argc == 5 && strcmp(argv[1], "say") == 0) {
        return cmd_say(argv[2], argv[3], argv[4]);
    }
    fprintf(stderr, "usage: %s table | check PACK | make OUT | say KIND MODE PAISE\n", argv[0]);
    return 2;
}
