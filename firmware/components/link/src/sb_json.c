/*
 * sb_json.c - strict JSON reader and writer. See sb_json.h.
 */
#include "sb_json.h"

#include <string.h>

#define CP_END (-1) /* closing quote consumed */
#define CP_ERR (-2)

static bool is_ws(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static const uint8_t *skip_ws(const uint8_t *p, const uint8_t *end)
{
    while (p < end && is_ws(*p)) {
        p++;
    }
    return p;
}

static int hex_val(uint8_t c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Four hex digits at p. Returns 0..0xFFFF, or -1. */
static int32_t hex4(const uint8_t *p, const uint8_t *end)
{
    int32_t v = 0;
    int i;

    if ((size_t)(end - p) < 4u) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        int h = hex_val(p[i]);
        if (h < 0) {
            return -1;
        }
        v = (v << 4) | h;
    }
    return v;
}

/*
 * Decode one UTF-8 sequence whose first byte c (>= 0x80) was already taken
 * from *pp. Strict: shortest form only, no surrogates, at most U+10FFFF.
 */
static int32_t utf8_tail(uint8_t c, const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    int32_t cp;
    unsigned need;
    uint8_t lo = 0x80u;
    uint8_t hi = 0xBFu;
    unsigned i;

    if (c >= 0xC2u && c <= 0xDFu) {
        need = 1;
        cp = c & 0x1Fu;
    } else if (c >= 0xE0u && c <= 0xEFu) {
        need = 2;
        cp = c & 0x0Fu;
        if (c == 0xE0u) {
            lo = 0xA0u; /* no overlong three-byte forms */
        } else if (c == 0xEDu) {
            hi = 0x9Fu; /* no surrogates U+D800..U+DFFF */
        }
    } else if (c >= 0xF0u && c <= 0xF4u) {
        need = 3;
        cp = c & 0x07u;
        if (c == 0xF0u) {
            lo = 0x90u; /* no overlong four-byte forms */
        } else if (c == 0xF4u) {
            hi = 0x8Fu; /* nothing above U+10FFFF */
        }
    } else {
        return CP_ERR; /* stray continuation byte, 0xC0, 0xC1, 0xF5..0xFF */
    }
    if ((size_t)(end - p) < need) {
        return CP_ERR;
    }
    for (i = 0; i < need; i++) {
        uint8_t b = p[i];
        if (b < lo || b > hi) {
            return CP_ERR;
        }
        cp = (cp << 6) | (int32_t)(b & 0x3Fu);
        lo = 0x80u;
        hi = 0xBFu;
    }
    *pp = p + need;
    return cp;
}

/*
 * Next code point of a JSON string. *pp points inside the string (just after
 * the opening quote at first). Returns the code point, CP_END once the
 * closing quote has been consumed, or CP_ERR.
 */
static int32_t str_next(const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    uint8_t c;
    int32_t cp;

    if (p >= end) {
        return CP_ERR;
    }
    c = *p++;
    if (c == '"') {
        *pp = p;
        return CP_END;
    }
    if (c < 0x20u) {
        return CP_ERR; /* control characters must be escaped */
    }
    if (c == '\\') {
        if (p >= end) {
            return CP_ERR;
        }
        c = *p++;
        switch (c) {
        case '"': cp = '"'; break;
        case '\\': cp = '\\'; break;
        case '/': cp = '/'; break;
        case 'b': cp = '\b'; break;
        case 'f': cp = '\f'; break;
        case 'n': cp = '\n'; break;
        case 'r': cp = '\r'; break;
        case 't': cp = '\t'; break;
        case 'u':
            cp = hex4(p, end);
            if (cp < 0) {
                return CP_ERR;
            }
            p += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                int32_t low;
                if ((size_t)(end - p) < 6u || p[0] != '\\' || p[1] != 'u') {
                    return CP_ERR; /* high surrogate with no partner */
                }
                low = hex4(p + 2, end);
                if (low < 0xDC00 || low > 0xDFFF) {
                    return CP_ERR;
                }
                p += 6;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                return CP_ERR; /* low surrogate on its own */
            }
            break;
        default:
            return CP_ERR;
        }
    } else if (c < 0x80u) {
        cp = c;
    } else {
        cp = utf8_tail(c, &p, end);
        if (cp < 0) {
            return CP_ERR;
        }
    }
    *pp = p;
    return cp;
}

/* p points at the opening quote. Returns the byte after the closing quote,
 * or NULL if the string is not valid. */
static const uint8_t *scan_string(const uint8_t *p, const uint8_t *end)
{
    int32_t cp;

    if (p >= end || *p != '"') {
        return NULL;
    }
    p++;
    do {
        cp = str_next(&p, end);
    } while (cp >= 0);
    return cp == CP_END ? p : NULL;
}

/* Number grammar of RFC 8259. Returns the end, or NULL. *plain_uint is set
 * when the number is a non-negative integer with no fraction or exponent. */
static const uint8_t *scan_number(const uint8_t *p, const uint8_t *end, bool *plain_uint)
{
    bool plain = true;

    if (p < end && *p == '-') {
        plain = false;
        p++;
    }
    if (p >= end) {
        return NULL;
    }
    if (*p == '0') {
        p++;
    } else if (*p >= '1' && *p <= '9') {
        while (p < end && *p >= '0' && *p <= '9') {
            p++;
        }
    } else {
        return NULL;
    }
    if (p < end && *p == '.') {
        plain = false;
        p++;
        if (p >= end || *p < '0' || *p > '9') {
            return NULL;
        }
        while (p < end && *p >= '0' && *p <= '9') {
            p++;
        }
    }
    if (p < end && (*p == 'e' || *p == 'E')) {
        plain = false;
        p++;
        if (p < end && (*p == '+' || *p == '-')) {
            p++;
        }
        if (p >= end || *p < '0' || *p > '9') {
            return NULL;
        }
        while (p < end && *p >= '0' && *p <= '9') {
            p++;
        }
    }
    if (plain_uint != NULL) {
        *plain_uint = plain;
    }
    return p;
}

static const uint8_t *scan_literal(const uint8_t *p, const uint8_t *end, const char *word)
{
    size_t n = strlen(word);

    if ((size_t)(end - p) < n || memcmp(p, word, n) != 0) {
        return NULL;
    }
    return p + n;
}

/* A value that is not an object or an array. Returns its end, or NULL. */
static const uint8_t *scan_scalar(const uint8_t *p, const uint8_t *end)
{
    if (p >= end) {
        return NULL;
    }
    switch (*p) {
    case '"':
        return scan_string(p, end);
    case 't':
        return scan_literal(p, end, "true");
    case 'f':
        return scan_literal(p, end, "false");
    case 'n':
        return scan_literal(p, end, "null");
    default:
        return scan_number(p, end, NULL);
    }
}

/*
 * Skip one whole value starting at p (white space already skipped).
 * Returns the byte after it, or NULL. Not recursive: nesting is counted.
 * It checks tokens but not the comma and colon structure, so it is used
 * only on text that sb_json_parse_object() has accepted or is in the middle
 * of accepting. It never reads at or past end.
 */
static const uint8_t *skip_value(const uint8_t *p, const uint8_t *end)
{
    unsigned depth = 0;

    for (;;) {
        p = skip_ws(p, end);
        if (p >= end) {
            return NULL;
        }
        if (*p == '{' || *p == '[') {
            depth++;
            p++;
        } else if (*p == '}' || *p == ']') {
            if (depth == 0u) {
                return NULL;
            }
            depth--;
            p++;
        } else if (*p == ',' || *p == ':') {
            if (depth == 0u) {
                return NULL;
            }
            p++;
            continue;
        } else {
            p = scan_scalar(p, end);
            if (p == NULL) {
                return NULL;
            }
        }
        if (depth == 0u) {
            return p;
        }
    }
}

/* Do the two strings (each pointing at its opening quote) hold the same
 * text once unescaped? Both must be valid strings. */
static bool strings_equal(const uint8_t *a, const uint8_t *b, const uint8_t *end)
{
    a++;
    b++;
    for (;;) {
        int32_t ca = str_next(&a, end);
        int32_t cb = str_next(&b, end);
        if (ca != cb || ca == CP_ERR) {
            return false;
        }
        if (ca == CP_END) {
            return true;
        }
    }
}

/*
 * Is the key at `key` (its opening quote) different from every earlier key
 * of the object that starts at `obj` (its opening brace)? Everything
 * between obj and key has already been accepted by the parser.
 */
static bool key_is_new(const uint8_t *obj, const uint8_t *key, const uint8_t *end)
{
    const uint8_t *p = obj + 1;

    for (;;) {
        p = skip_ws(p, end);
        if (p >= key) {
            return p == key;
        }
        if (strings_equal(p, key, end)) {
            return false;
        }
        p = scan_string(p, end);
        if (p == NULL) {
            return false;
        }
        p = skip_ws(p, end);
        if (p >= key || *p != ':') {
            return false;
        }
        p = skip_value(p + 1, key);
        if (p == NULL) {
            return false;
        }
        p = skip_ws(p, end);
        if (p >= key || *p != ',') {
            return false;
        }
        p++;
    }
}

bool sb_json_parse_object(const uint8_t *doc, size_t len, sb_json_val_t *root)
{
    /* For each open container: where it starts, and whether it is an object. */
    const uint8_t *start[SB_JSON_MAX_DEPTH];
    bool is_obj[SB_JSON_MAX_DEPTH];
    unsigned depth = 0;
    const uint8_t *p;
    const uint8_t *end;
    const uint8_t *obj_end = NULL;
    /* What the loop expects next. */
    enum { WANT_VALUE, WANT_KEY, AFTER_VALUE } want = WANT_VALUE;

    if (root != NULL) {
        root->p = NULL;
        root->len = 0;
    }
    if (doc == NULL || root == NULL || len == 0u) {
        return false;
    }
    end = doc + len;
    p = skip_ws(doc, end);
    if (p >= end || *p != '{') {
        return false; /* also rejects a byte-order mark */
    }

    while (p != NULL) {
        p = skip_ws(p, end);
        if (p >= end) {
            return false;
        }
        if (want == WANT_VALUE) {
            if (*p == '{' || *p == '[') {
                bool obj = (*p == '{');
                if (depth >= SB_JSON_MAX_DEPTH) {
                    return false;
                }
                start[depth] = p;
                is_obj[depth] = obj;
                depth++;
                p = skip_ws(p + 1, end);
                if (p >= end) {
                    return false;
                }
                if (*p == (obj ? '}' : ']')) {
                    /* An empty container. */
                    depth--;
                    p++;
                    want = AFTER_VALUE;
                    if (depth == 0u) {
                        obj_end = p;
                        p = skip_ws(p, end);
                        if (p != end) {
                            return false;
                        }
                        break;
                    }
                } else {
                    want = obj ? WANT_KEY : WANT_VALUE;
                }
            } else {
                p = scan_scalar(p, end);
                want = AFTER_VALUE;
            }
        } else if (want == WANT_KEY) {
            const uint8_t *key = p;
            /* depth >= 1 here: a key is only wanted inside an object. */
            p = scan_string(p, end);
            if (p == NULL || !key_is_new(start[depth - 1u], key, end)) {
                return false;
            }
            p = skip_ws(p, end);
            if (p >= end || *p != ':') {
                return false;
            }
            p++;
            want = WANT_VALUE;
        } else { /* AFTER_VALUE */
            if (depth == 0u) {
                /* The top-level object has closed (it was empty). Only white
                 * space may follow, and skip_ws found something else. */
                return false;
            }
            if (*p == ',') {
                p++;
                want = is_obj[depth - 1u] ? WANT_KEY : WANT_VALUE;
            } else if (*p == (is_obj[depth - 1u] ? '}' : ']')) {
                depth--;
                p++;
                if (depth == 0u) {
                    obj_end = p;
                    p = skip_ws(p, end);
                    if (p != end) {
                        return false;
                    }
                    break;
                }
            } else {
                return false;
            }
        }
    }
    if (p == NULL || obj_end == NULL) {
        return false;
    }
    root->p = skip_ws(doc, end);
    root->len = (size_t)(obj_end - root->p);
    return true;
}

sb_json_type_t sb_json_type(sb_json_val_t v)
{
    if (v.p == NULL || v.len == 0u) {
        return SB_JSON_INVALID;
    }
    switch (v.p[0]) {
    case '{': return SB_JSON_OBJECT;
    case '[': return SB_JSON_ARRAY;
    case '"': return SB_JSON_STRING;
    case 't': return SB_JSON_TRUE;
    case 'f': return SB_JSON_FALSE;
    case 'n': return SB_JSON_NULL;
    default:
        return (v.p[0] == '-' || (v.p[0] >= '0' && v.p[0] <= '9')) ? SB_JSON_NUMBER
                                                                  : SB_JSON_INVALID;
    }
}

/* Does the JSON string at p equal the plain ASCII key? */
static bool key_matches(const uint8_t *p, const uint8_t *end, const char *key)
{
    p++;
    for (;;) {
        int32_t cp = str_next(&p, end);
        if (cp == CP_END) {
            return *key == '\0';
        }
        if (cp < 0 || *key == '\0' || cp != (int32_t)(unsigned char)*key) {
            return false;
        }
        key++;
    }
}

bool sb_json_object_get(sb_json_val_t obj, const char *key, sb_json_val_t *out)
{
    const uint8_t *p;
    const uint8_t *end;

    if (out != NULL) {
        out->p = NULL;
        out->len = 0;
    }
    if (out == NULL || key == NULL || sb_json_type(obj) != SB_JSON_OBJECT) {
        return false;
    }
    end = obj.p + obj.len;
    p = skip_ws(obj.p + 1, end);
    if (p < end && *p == '}') {
        return false;
    }
    for (;;) {
        const uint8_t *k = p;
        const uint8_t *v;
        const uint8_t *ve;
        bool hit;

        if (p >= end || *p != '"') {
            return false;
        }
        hit = key_matches(k, end, key);
        p = scan_string(k, end);
        if (p == NULL) {
            return false;
        }
        p = skip_ws(p, end);
        if (p >= end || *p != ':') {
            return false;
        }
        v = skip_ws(p + 1, end);
        ve = skip_value(v, end);
        if (ve == NULL) {
            return false;
        }
        if (hit) {
            out->p = v;
            out->len = (size_t)(ve - v);
            return true;
        }
        p = skip_ws(ve, end);
        if (p >= end || *p != ',') {
            return false; /* '}' : the key is not there */
        }
        p = skip_ws(p + 1, end);
    }
}

/* UTF-8 encode cp at out (room for 4 bytes is the caller's business).
 * Returns the number of bytes. cp is a valid scalar value. */
static size_t utf8_put(int32_t cp, char *out)
{
    uint32_t u = (uint32_t)cp;

    if (u < 0x80u) {
        out[0] = (char)u;
        return 1;
    }
    if (u < 0x800u) {
        out[0] = (char)(0xC0u | (u >> 6));
        out[1] = (char)(0x80u | (u & 0x3Fu));
        return 2;
    }
    if (u < 0x10000u) {
        out[0] = (char)(0xE0u | (u >> 12));
        out[1] = (char)(0x80u | ((u >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (u & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (u >> 18));
    out[1] = (char)(0x80u | ((u >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((u >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (u & 0x3Fu));
    return 4;
}

bool sb_json_get_string(sb_json_val_t v, char *out, size_t cap, size_t *bytes, size_t *chars)
{
    const uint8_t *p;
    const uint8_t *end;
    size_t n = 0;
    size_t cps = 0;

    if (bytes != NULL) {
        *bytes = 0;
    }
    if (chars != NULL) {
        *chars = 0;
    }
    if (out == NULL || cap == 0u) {
        return false;
    }
    out[0] = '\0';
    if (sb_json_type(v) != SB_JSON_STRING) {
        return false;
    }
    p = v.p + 1;
    end = v.p + v.len;
    for (;;) {
        char tmp[4];
        size_t k;
        int32_t cp = str_next(&p, end);

        if (cp == CP_END) {
            break;
        }
        if (cp <= 0) { /* an error, or U+0000 */
            out[0] = '\0';
            return false;
        }
        k = utf8_put(cp, tmp);
        if (k >= cap - n) { /* keep one byte for the NUL */
            out[0] = '\0';
            return false;
        }
        memcpy(out + n, tmp, k);
        n += k;
        cps++;
    }
    if (p != end) {
        out[0] = '\0';
        return false;
    }
    out[n] = '\0';
    if (bytes != NULL) {
        *bytes = n;
    }
    if (chars != NULL) {
        *chars = cps;
    }
    return true;
}

bool sb_json_get_uint(sb_json_val_t v, uint64_t max, uint64_t *out)
{
    uint64_t val = 0;
    size_t i;

    if (out == NULL) {
        return false;
    }
    *out = 0;
    if (v.p == NULL || v.len == 0u) {
        return false;
    }
    if (max > SB_JSON_MAX_UINT) {
        max = SB_JSON_MAX_UINT;
    }
    if (v.p[0] == '0' && v.len != 1u) {
        return false; /* leading zero, or "0.5", "0e1" */
    }
    for (i = 0; i < v.len; i++) {
        uint8_t c = v.p[i];
        uint64_t d;
        if (c < '0' || c > '9') {
            return false; /* minus sign, fraction, exponent, anything else */
        }
        d = (uint64_t)(c - '0');
        if (val > (max - d) / 10u) {
            return false; /* would pass max: no overflow is possible */
        }
        val = val * 10u + d;
    }
    *out = val;
    return true;
}

bool sb_json_get_bool(sb_json_val_t v, bool *out)
{
    if (out == NULL) {
        return false;
    }
    *out = false;
    if (v.p != NULL && v.len == 4u && memcmp(v.p, "true", 4) == 0) {
        *out = true;
        return true;
    }
    return v.p != NULL && v.len == 5u && memcmp(v.p, "false", 5) == 0;
}

/* ---- writer --------------------------------------------------------- */

bool sb_json_utf8_valid(const char *s, size_t len, size_t *chars)
{
    const uint8_t *p = (const uint8_t *)s;
    const uint8_t *end;
    size_t n = 0;

    if (chars != NULL) {
        *chars = 0;
    }
    if (s == NULL) {
        return false;
    }
    end = p + len;
    while (p < end) {
        uint8_t c = *p++;
        if (c == 0u) {
            return false;
        }
        if (c >= 0x80u && utf8_tail(c, &p, end) < 0) {
            return false;
        }
        n++;
    }
    if (chars != NULL) {
        *chars = n;
    }
    return true;
}

static void w_raw(sb_json_writer_t *w, const char *s, size_t n)
{
    if (!w->ok) {
        return;
    }
    if (n >= w->cap - w->len) { /* always keep one byte for the NUL */
        w->ok = false;
        return;
    }
    memcpy(w->buf + w->len, s, n);
    w->len += n;
}

static void w_quoted(sb_json_writer_t *w, const char *s)
{
    static const char hex[] = "0123456789abcdef";
    size_t n;
    size_t i;

    if (!w->ok) {
        return;
    }
    if (s == NULL) {
        w->ok = false;
        return;
    }
    n = strlen(s);
    if (!sb_json_utf8_valid(s, n, NULL)) {
        w->ok = false;
        return;
    }
    w_raw(w, "\"", 1);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') {
            w_raw(w, "\\\"", 2);
        } else if (c == '\\') {
            w_raw(w, "\\\\", 2);
        } else if (c < 0x20u) {
            char esc[6] = { '\\', 'u', '0', '0', '0', '0' };
            esc[4] = hex[c >> 4];
            esc[5] = hex[c & 0x0Fu];
            w_raw(w, esc, 6);
        } else {
            w_raw(w, &s[i], 1);
        }
    }
    w_raw(w, "\"", 1);
}

static void w_key(sb_json_writer_t *w, const char *key)
{
    if (!w->first) {
        w_raw(w, ",", 1);
    }
    w->first = false;
    w_quoted(w, key);
    w_raw(w, ":", 1);
}

static void w_u64(sb_json_writer_t *w, uint64_t v)
{
    char rev[20];
    char fwd[20];
    size_t n = 0;
    size_t i;

    do {
        rev[n++] = (char)('0' + (char)(v % 10u));
        v /= 10u;
    } while (v != 0u);
    for (i = 0; i < n; i++) {
        fwd[i] = rev[n - 1u - i];
    }
    w_raw(w, fwd, n);
}

void sb_json_w_begin(sb_json_writer_t *w, char *buf, size_t cap)
{
    if (w == NULL) {
        return;
    }
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->first = true;
    w->ok = (buf != NULL && cap >= 3u);
    if (buf != NULL && cap > 0u) {
        buf[0] = '\0';
    }
    w_raw(w, "{", 1);
}

void sb_json_w_string(sb_json_writer_t *w, const char *key, const char *value)
{
    if (w == NULL) {
        return;
    }
    w_key(w, key);
    w_quoted(w, value);
}

void sb_json_w_uint(sb_json_writer_t *w, const char *key, uint64_t value)
{
    if (w == NULL) {
        return;
    }
    w_key(w, key);
    w_u64(w, value);
}

void sb_json_w_int(sb_json_writer_t *w, const char *key, int64_t value)
{
    if (w == NULL) {
        return;
    }
    w_key(w, key);
    if (value < 0) {
        w_raw(w, "-", 1);
        /* -(value + 1) + 1 cannot overflow, even for INT64_MIN. */
        w_u64(w, (uint64_t)(-(value + 1)) + 1u);
    } else {
        w_u64(w, (uint64_t)value);
    }
}

void sb_json_w_bool(sb_json_writer_t *w, const char *key, bool value)
{
    if (w == NULL) {
        return;
    }
    w_key(w, key);
    if (value) {
        w_raw(w, "true", 4);
    } else {
        w_raw(w, "false", 5);
    }
}

size_t sb_json_w_finish(sb_json_writer_t *w)
{
    if (w == NULL) {
        return 0;
    }
    w_raw(w, "}", 1);
    if (!w->ok) {
        if (w->buf != NULL && w->cap > 0u) {
            w->buf[0] = '\0';
        }
        w->len = 0;
        return 0;
    }
    w->buf[w->len] = '\0';
    return w->len;
}
