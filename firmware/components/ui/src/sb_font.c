/* sb_font.c - see sb_font.h. */
#include "sb_font.h"

#include <string.h>

const uint8_t *sb_font_glyph(sb_font_t font, uint32_t cp)
{
    const sb_font_face_t *f;
    size_t i;

    if ((unsigned)font >= (unsigned)SB_FONT_COUNT) {
        return NULL;
    }
    if (cp >= 0x20u && cp <= 0x7Eu) {
        i = cp - 0x20u;
    } else if (cp >= 0xA0u && cp <= 0xFFu) {
        i = 95u + (cp - 0xA0u);
    } else if (cp == SB_FONT_RUPEE) {
        i = SB_FONT_GLYPHS - 1u;
    } else {
        return NULL;
    }
    f = &sb_font_faces[font];
    return f->data + i * f->row_bytes * f->height;
}

size_t sb_font_utf8_next(const char *s, size_t len, uint32_t *code_point)
{
    static const uint32_t least[5] = { 0u, 0u, 0x80u, 0x800u, 0x10000u };
    const uint8_t *p = (const uint8_t *)s;
    uint32_t cp;
    size_t n;
    size_t i;

    if (s == NULL || len == 0u || code_point == NULL) {
        return 0;
    }
    *code_point = 0xFFFDu;
    if (p[0] < 0x80u) {
        *code_point = p[0];
        return 1;
    }
    if ((p[0] & 0xE0u) == 0xC0u) {
        n = 2;
        cp = p[0] & 0x1Fu;
    } else if ((p[0] & 0xF0u) == 0xE0u) {
        n = 3;
        cp = p[0] & 0x0Fu;
    } else if ((p[0] & 0xF8u) == 0xF0u) {
        n = 4;
        cp = p[0] & 0x07u;
    } else {
        return 1;
    }
    if (n > len) {
        return 1;
    }
    for (i = 1; i < n; i++) {
        if ((p[i] & 0xC0u) != 0x80u) {
            return 1;
        }
        cp = (cp << 6) | (p[i] & 0x3Fu);
    }
    if (cp < least[n] || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        return 1;
    }
    *code_point = cp;
    return n;
}

size_t sb_font_text_chars(const char *s)
{
    size_t len = s == NULL ? 0u : strlen(s);
    size_t at = 0;
    size_t count = 0;
    uint32_t cp;

    while (at < len) {
        at += sb_font_utf8_next(s + at, len - at, &cp);
        count++;
    }
    return count;
}

bool sb_font_can_draw(const char *s)
{
    size_t len = s == NULL ? 0u : strlen(s);
    size_t at = 0;
    uint32_t cp;

    while (at < len) {
        at += sb_font_utf8_next(s + at, len - at, &cp);
        if (sb_font_glyph(SB_FONT_8X16, cp) == NULL) {
            return false;
        }
    }
    return true;
}
