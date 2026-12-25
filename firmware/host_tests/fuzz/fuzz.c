/*
 * fuzz.c - the engine: corpus, coverage, mutation loop, failure report,
 * replay and shrinking. See fuzz.h.
 *
 * This file is compiled without -fsanitize-coverage: it holds the coverage
 * callback itself.
 */
#define _DEFAULT_SOURCE /* sigaction, setitimer, fork, MAP_ANONYMOUS */

#include "fuzz.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define INPUT_MAX 8192u    /* no target has a longer input */
#define CORPUS_MAX 6000u   /* inputs kept */
#define CORPUS_BYTES (24u * 1024u * 1024u)
#define HANG_S 10          /* processor seconds without a new case */
#define EXIT_FOUND 1       /* a failure was found */
#define EXIT_USAGE 2

/* Sanitizer settings that do not depend on the caller's environment. abort()
 * leads to on_abort() below, which prints the input. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "abort_on_error=1:detect_leaks=0:quarantine_size_mb=16:malloc_context_size=6:"
           "hard_rss_limit_mb=900:allocator_may_return_null=1";
}

const char *__ubsan_default_options(void);
const char *__ubsan_default_options(void)
{
    return "abort_on_error=1:print_stacktrace=1";
}

/* ---- random numbers -------------------------------------------------- */

void fz_rng_seed(fz_rng_t *r, uint64_t seed)
{
    r->s = seed;
}

uint64_t fz_rnd64(fz_rng_t *r)
{
    /* splitmix64: any seed is good, also 0 */
    uint64_t z = (r->s += UINT64_C(0x9E3779B97F4A7C15));

    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

uint32_t fz_rnd(fz_rng_t *r, uint32_t n)
{
    return n == 0u ? 0u : (uint32_t)((fz_rnd64(r) >> 16) % n);
}

uint64_t fz_edge(fz_rng_t *r)
{
    static const uint64_t at[] = {
        0u, 1u, 2u, 8u, 10u, 16u, 17u, 32u, 34u, 40u, 64u, 80u, 100u, 127u, 128u, 152u, 192u,
        255u, 256u, 425u, 512u, 600u, 768u, 1000u, 1024u, 4096u, 4128u, 10000u, 32768u, 65535u,
        65536u, 100000u, 1000000u, 10000000u, UINT64_C(99999999999), UINT64_C(100000000000),
        2147483647u, 2147483648u, 4294967295u, UINT64_C(4294967296),
        UINT64_C(9007199254740991), UINT64_C(9007199254740992), UINT64_C(9223372036854775807),
        UINT64_C(9223372036854775808), UINT64_MAX
    };
    uint64_t v = at[fz_rnd(r, (uint32_t)(sizeof at / sizeof at[0]))];

    switch (fz_rnd(r, 4)) {
    case 0: return v + 1u;
    case 1: return v - 1u;
    default: return v;
    }
}

/* ---- mutation: bytes ------------------------------------------------- */

/* Replace buf[at..end) by with[0..n). Does nothing if it does not fit. */
static size_t put(uint8_t *buf, size_t len, size_t cap, size_t at, size_t end, const void *with,
                  size_t n)
{
    if (at > end || end > len || len - (end - at) + n > cap) {
        return len;
    }
    memmove(buf + at + n, buf + end, len - end);
    if (n > 0u) {
        memcpy(buf + at, with, n);
    }
    return len - (end - at) + n;
}

static size_t mutate_bytes(fz_rng_t *r, uint8_t *buf, size_t len, size_t cap)
{
    static uint8_t piece[INPUT_MAX];
    size_t at = fz_rnd(r, (uint32_t)len);
    size_t n;
    size_t i;
    uint64_t v;

    if (len == 0u) {
        n = 1u + fz_rnd(r, 32);
        n = n < cap ? n : cap;
        for (i = 0; i < n; i++) {
            buf[i] = (uint8_t)fz_rnd(r, 256);
        }
        return n;
    }
    switch (fz_rnd(r, 12)) {
    case 0:
        buf[at] ^= (uint8_t)(1u << fz_rnd(r, 8));
        return len;
    case 1:
        buf[at] = (uint8_t)fz_rnd(r, 256);
        return len;
    case 2: /* a small step: event codes and lengths */
        buf[at] = (uint8_t)(buf[at] + (fz_rnd(r, 2) != 0u ? 1u : 255u));
        return len;
    case 3: /* insert random bytes */
        n = 1u + fz_rnd(r, 16);
        for (i = 0; i < n; i++) {
            piece[i] = (uint8_t)fz_rnd(r, 256);
        }
        return put(buf, len, cap, at, at, piece, n);
    case 4: /* cut a piece out */
        n = 1u + fz_rnd(r, (uint32_t)(len - at < 64u ? len - at : 64u));
        return put(buf, len, cap, at, at + (n < len - at ? n : len - at), NULL, 0);
    case 5: /* cut the end off */
        return fz_rnd(r, 4) == 0u ? at : len;
    case 6: /* repeat a piece, here or somewhere else */
        n = 1u + fz_rnd(r, (uint32_t)(len - at < 64u ? len - at : 64u));
        n = n < len - at ? n : len - at;
        memcpy(piece, buf + at, n);
        i = fz_rnd(r, 2) != 0u ? at : fz_rnd(r, (uint32_t)len + 1u);
        return put(buf, len, cap, i, i, piece, n);
    case 7: /* copy a piece over another one */
        n = 1u + fz_rnd(r, (uint32_t)(len - at < 32u ? len - at : 32u));
        n = n < len - at ? n : len - at;
        i = fz_rnd(r, (uint32_t)(len - n) + 1u);
        memmove(buf + i, buf + at, n);
        return len;
    case 8: /* one byte many times */
        n = 1u + fz_rnd(r, 64);
        memset(piece, (int)fz_rnd(r, 256), n);
        return put(buf, len, cap, at, at, piece, n);
    default: /* a number on an edge, 1 to 8 bytes, either byte order */
        v = fz_edge(r);
        n = (size_t)1u << fz_rnd(r, 4);
        if (n > len - at) {
            n = len - at;
        }
        if (fz_rnd(r, 2) != 0u) {
            for (i = 0; i < n; i++) {
                buf[at + i] = (uint8_t)(v >> (8u * i));
            }
        } else {
            for (i = 0; i < n; i++) {
                buf[at + n - 1u - i] = (uint8_t)(v >> (8u * i));
            }
        }
        return len;
    }
}

/* ---- mutation: JSON text --------------------------------------------- */

typedef struct {
    size_t at;
    size_t end;
    char kind; /* 's' string, 'k' key, 'n' number, 'w' word, 'b' object or array */
} span_t;

#define SPANS_MAX 96u

static size_t skip_space(const uint8_t *b, size_t n, size_t i)
{
    while (i < n && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n' || b[i] == '\r')) {
        i++;
    }
    return i;
}

/* Finds the values of a text that need not be valid JSON. */
static size_t spans_of(const uint8_t *b, size_t n, span_t *out)
{
    size_t open[16];
    size_t depth = 0;
    size_t count = 0;
    size_t i = 0;

    while (i < n && count < SPANS_MAX) {
        size_t start = i;
        uint8_t c = b[i];

        if (c == '"') {
            i++;
            while (i < n && b[i] != '"') {
                i += b[i] == '\\' ? 2u : 1u;
            }
            i = i < n ? i + 1u : n;
            out[count].kind = 's';
            if (skip_space(b, n, i) < n && b[skip_space(b, n, i)] == ':') {
                out[count].kind = 'k';
            }
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            while (i < n && b[i] != 0u && strchr("0123456789+-.eE", b[i]) != NULL) {
                i++;
            }
            out[count].kind = 'n';
        } else if (c >= 'a' && c <= 'z') {
            while (i < n && b[i] >= 'a' && b[i] <= 'z') {
                i++;
            }
            out[count].kind = 'w';
        } else {
            i++;
            if ((c == '{' || c == '[') && depth < 16u) {
                open[depth++] = start;
                continue;
            }
            if ((c != '}' && c != ']') || depth == 0u) {
                continue;
            }
            start = open[--depth];
            out[count].kind = 'b';
        }
        out[count].at = start;
        out[count].end = i;
        count++;
    }
    return count;
}

/* A random span of a kind in `kinds`, or NULL. */
static const span_t *pick(fz_rng_t *r, const span_t *s, size_t count, const char *kinds)
{
    size_t from = fz_rnd(r, (uint32_t)count);
    size_t i;

    for (i = 0; i < count; i++) {
        const span_t *one = &s[(from + i) % count];

        if (strchr(kinds, one->kind) != NULL) {
            return one;
        }
    }
    return NULL;
}

/* The member that begins with this key: *end is where its value ends. */
static bool member_end(const uint8_t *b, size_t n, const span_t *s, size_t count,
                       const span_t *key, size_t *end)
{
    size_t v = skip_space(b, n, key->end);
    size_t i;

    v = v < n && b[v] == ':' ? skip_space(b, n, v + 1u) : n;
    for (i = 0; i < count; i++) {
        if (s[i].at == v && s[i].kind != 'k') {
            *end = s[i].end;
            return true;
        }
    }
    return false;
}

static const char *const NUMBERS[] = {
    "-0", "-1", "00", "01", "+1", "1.0", "1.", ".5", "1e2", "1E+2", "1e-2", "1e999", "0x10",
    "100.0", "99", "100", "101", "9999999", "10000000", "10000001", "99999999999",
    "100000000000", "4294967295", "4294967296", "9007199254740991", "9007199254740992",
    "9223372036854775807", "9223372036854775808", "18446744073709551615",
    "18446744073709551616", "184467440737095516160", "100000000000000000000000000000",
    "0", "1", "600", "601", "NaN", "Infinity", "-Infinity", "-", "1_0", "12550"
};

static const char *const WORDS[] = {
    "null", "true", "false", "\"\"", "[]", "{}", "[null]", "{\"a\":1}", "\"true\"", "\"100\"",
    "nul", "True", "None", "undefined", "'a'", "\"\\u0000\"", "\"\\ud800\"", "\"\\udc00\"",
    "\"\\ud83d\\ude00\"", "\"\\ud83dx\"", "\"\\u0041\"", "\"\\x41\"", "\"\\/\"", "\"\\\"\"",
    "\"en\"", "\"hi\"", "\"en+hi\"", "\"mismatch\"", "\"orphan\"", "\"expired\"", "\"cancelled\"",
    "\"failed\"", "\"amount\"", "\"busy\"", "\"gateway\"", "\"disabled\"", "\"rate\"",
    "\"https://\"", "\"https://a\"", "\"upi://\"", "\"upi:/\"", "\"0011223344556677\"",
    "\"001122334455667A\"", "\"ready\"", "\"sale.paid\"", "\"sale.qr\"", "\"alert\"", "\"ack\""
};

static const char *const KEYS[] = {
    "\"t\"", "\"msg\"", "\"sale\"", "\"ref\"", "\"amount\"", "\"late\"", "\"age\"", "\"payer\"",
    "\"upi\"", "\"ttl\"", "\"cfg\"", "\"min\"", "\"max\"", "\"lang\"", "\"payee\"", "\"time\"",
    "\"code\"", "\"reason\"", "\"url\"", "\"sha256\"", "\"size\"", "\"version\"", "\"\\u0074\"",
    "\"T\"", "\"\"", "\"x\"", "\"ns\"", "\"proof\"", "\"\\u0000\""
};

/* What may stand inside a string: good and bad UTF-8, escapes, raw controls. */
static const struct {
    const char *text;
    size_t len;
} INSIDE[] = {
    { "\xC0\x80", 2 }, { "\xC1\xBF", 2 }, { "\xE0\x80\x80", 3 }, { "\xE0\x9F\xBF", 3 },
    { "\xED\xA0\x80", 3 }, { "\xED\xBF\xBF", 3 }, { "\xF0\x8F\xBF\xBF", 4 },
    { "\xF4\x90\x80\x80", 4 }, { "\xF8\x88\x80\x80\x80", 5 }, { "\xFE", 1 }, { "\xFF", 1 },
    { "\x80", 1 }, { "\xC2", 1 }, { "\xE2\x82", 2 }, { "\xF0\x9F\x98", 3 }, { "\0", 1 },
    { "\x01", 1 }, { "\x1F", 1 }, { "\n", 1 }, { "\x7F", 1 }, { "\xC2\x80", 2 },
    { "\xDF\xBF", 2 }, { "\xE0\xA0\x80", 3 }, { "\xEF\xBF\xBF", 3 }, { "\xEE\x80\x80", 3 },
    { "\xF0\x90\x80\x80", 4 }, { "\xF4\x8F\xBF\xBF", 4 }, { "\xE2\x82\xB9", 3 },
    { "\xEF\xBB\xBF", 3 }, { "\\u0000", 6 }, { "\\ud800", 6 }, { "\\udfff", 6 },
    { "\\ud800\\u0041", 12 }, { "\\ud83d\\ude00", 12 }, { "\\uD83D\\uDE00", 12 },
    { "\\u00e9", 6 }, { "\\u12", 4 }, { "\\u12G4", 6 }, { "\\", 1 }, { "\\\\", 2 },
    { "\\b\\f\\n\\r\\t", 10 }, { "\\a", 2 }, { "\"", 1 }, { "\\\"", 2 }, { "/", 1 }
};

/* Characters of 1 to 4 bytes, to fill a string up to a limit. */
static const char *const FILL[] = { "a", "\xC3\xA9", "\xE2\x82\xB9", "\xF0\x9F\x98\x80",
                                    "\\u0061", "\\u20b9" };

static size_t mutate_json(fz_rng_t *r, uint8_t *buf, size_t len, size_t cap)
{
    static const uint16_t sizes[] = { 0, 1, 15, 16, 17, 31, 32, 33, 39, 40, 41, 63, 64, 65,
                                      127, 128, 129, 160, 161, 425, 426, 506, 511, 512, 513, 900 };
    static span_t s[SPANS_MAX];
    static uint8_t text[INPUT_MAX];
    size_t count = spans_of(buf, len, s);
    const span_t *a;
    const span_t *b;
    const char *with;
    size_t n = 0;
    size_t end = 0;
    size_t i;

    if (count == 0u) {
        return mutate_bytes(r, buf, len, cap);
    }
    switch (fz_rnd(r, 13)) {
    case 0: /* a number on an edge */
        a = pick(r, s, count, "n");
        a = a == NULL ? pick(r, s, count, "snwb") : a;
        if (a == NULL) {
            return len;
        }
        if (fz_rnd(r, 2) != 0u) {
            with = NUMBERS[fz_rnd(r, (uint32_t)(sizeof NUMBERS / sizeof NUMBERS[0]))];
            return put(buf, len, cap, a->at, a->end, with, strlen(with));
        }
        n = (size_t)snprintf((char *)text, sizeof text, "%" PRIu64, fz_edge(r));
        return put(buf, len, cap, a->at, a->end, text, n);
    case 1: /* a value of another kind */
        a = pick(r, s, count, "snwb");
        if (a == NULL) {
            return len;
        }
        with = WORDS[fz_rnd(r, (uint32_t)(sizeof WORDS / sizeof WORDS[0]))];
        return put(buf, len, cap, a->at, a->end, with, strlen(with));
    case 2: /* a member twice, or with another member's value */
        a = pick(r, s, count, "k");
        if (a == NULL || !member_end(buf, len, s, count, a, &end) ||
            end - a->at + 1u > sizeof text) {
            return len;
        }
        n = end - a->at;
        memcpy(text, buf + a->at, n);
        text[n++] = ',';
        return put(buf, len, cap, a->at, a->at, text, n);
    case 3: /* a member less */
        a = pick(r, s, count, "k");
        if (a == NULL || !member_end(buf, len, s, count, a, &end)) {
            return len;
        }
        i = skip_space(buf, len, end);
        if (i < len && buf[i] == ',') {
            return put(buf, len, cap, a->at, i + 1u, NULL, 0);
        }
        i = a->at;
        while (i > 0u && buf[i - 1u] != ',' && buf[i - 1u] != '{') {
            i--;
        }
        return put(buf, len, cap, i > 0u && buf[i - 1u] == ',' ? i - 1u : i, end, NULL, 0);
    case 4: /* swap two values (or two keys) */
        a = pick(r, s, count, "snwbk");
        b = pick(r, s, count, a != NULL && a->kind == 'k' ? "k" : "snwb");
        if (a == NULL || b == NULL || a == b) {
            return len;
        }
        if (a->at > b->at) {
            const span_t *t = a;
            a = b;
            b = t;
        }
        if (a->end > b->at) {
            return len; /* one inside the other */
        }
        n = b->end - b->at;
        memcpy(text, buf + b->at, n);
        memcpy(text + n, buf + a->end, b->at - a->end);
        n += b->at - a->end;
        memcpy(text + n, buf + a->at, a->end - a->at);
        n += a->end - a->at;
        memcpy(buf + a->at, text, n);
        return len;
    case 5: /* another key */
        a = pick(r, s, count, "k");
        if (a == NULL) {
            return len;
        }
        with = KEYS[fz_rnd(r, (uint32_t)(sizeof KEYS / sizeof KEYS[0]))];
        return put(buf, len, cap, a->at, a->end, with, strlen(with));
    case 6: { /* put a value inside many brackets */
        size_t depth = fz_rnd(r, 8) == 0u ? 1u + fz_rnd(r, 900) : 1u + fz_rnd(r, 10);
        bool array = fz_rnd(r, 2) != 0u;
        size_t unit = array ? 1u : 5u;

        a = pick(r, s, count, "snwb");
        if (a == NULL || depth * (unit + 1u) + (a->end - a->at) > sizeof text) {
            return len;
        }
        for (i = 0; i < depth; i++) {
            memcpy(text + n, array ? "[" : "{\"a\":", unit);
            n += unit;
        }
        memcpy(text + n, buf + a->at, a->end - a->at);
        n += a->end - a->at;
        memset(text + n, array ? ']' : '}', depth);
        return put(buf, len, cap, a->at, a->end, text, n + depth);
    }
    case 7: /* something odd inside a string */
    case 8:
        a = pick(r, s, count, "sk");
        if (a == NULL || a->end - a->at < 2u) {
            return len;
        }
        i = fz_rnd(r, (uint32_t)(sizeof INSIDE / sizeof INSIDE[0]));
        n = a->at + 1u + fz_rnd(r, (uint32_t)(a->end - a->at - 1u));
        return put(buf, len, cap, n, n, INSIDE[i].text, INSIDE[i].len);
    case 9: { /* a string as long as a limit, or one more */
        size_t want = sizes[fz_rnd(r, (uint32_t)(sizeof sizes / sizeof sizes[0]))];
        size_t keep;

        a = pick(r, s, count, "s");
        if (a == NULL || a->end - a->at < 2u) {
            return len;
        }
        with = FILL[fz_rnd(r, 2) == 0u ? 0u
                                       : fz_rnd(r, (uint32_t)(sizeof FILL / sizeof FILL[0]))];
        keep = a->end - a->at - 2u; /* what is there stays: "upi://", "https://" */
        if (keep > want) {
            return put(buf, len, cap, a->at + 1u + want, a->end - 1u, NULL, 0);
        }
        while (keep + n / strlen(with) < want && n + strlen(with) < sizeof text) {
            memcpy(text + n, with, strlen(with));
            n += strlen(with);
        }
        return put(buf, len, cap, a->end - 1u, a->end - 1u, text, n);
    }
    case 10: /* a field nobody knows */
        a = pick(r, s, count, "k");
        if (a == NULL) {
            return len;
        }
        n = (size_t)snprintf((char *)text, sizeof text, "\"x%u\":%s,", (unsigned)fz_rnd(r, 100),
                             WORDS[fz_rnd(r, (uint32_t)(sizeof WORDS / sizeof WORDS[0]))]);
        return put(buf, len, cap, a->at, a->at, text, n);
    case 11: /* white space, and what only looks like it */
        a = pick(r, s, count, "snwbk");
        if (a == NULL) {
            return len;
        }
        with = &" \0\t\0\n\0\r\0\v\0\f\0\xA0\0,\0:\0}\0{\0"[2u * fz_rnd(r, 11)];
        i = fz_rnd(r, 2) != 0u ? a->at : a->end;
        return put(buf, len, cap, i, i, with, 1);
    default:
        return mutate_bytes(r, buf, len, cap);
    }
}

size_t fz_mutate(fz_rng_t *r, uint8_t *buf, size_t len, size_t cap, fz_kind_t kind)
{
    uint32_t k = 1u + fz_rnd(r, 5);

    while (k-- > 0u) {
        len = kind == FZ_JSON ? mutate_json(r, buf, len, cap) : mutate_bytes(r, buf, len, cap);
    }
    return len;
}

/* wire_lib.c takes only what is above, for diff_wire.py. */
#ifndef FUZZ_MUTATORS_ONLY

/* ---- reading events out of an input ---------------------------------- */

bool fz_end(const fz_in_t *in)
{
    return in->at >= in->n;
}

uint8_t fz_u8(fz_in_t *in)
{
    return in->at < in->n ? in->p[in->at++] : 0u;
}

uint16_t fz_u16(fz_in_t *in)
{
    uint32_t a = fz_u8(in);

    return (uint16_t)(a | ((uint32_t)fz_u8(in) << 8));
}

uint32_t fz_u32(fz_in_t *in)
{
    uint32_t a = fz_u16(in);

    return a | ((uint32_t)fz_u16(in) << 16);
}

uint64_t fz_u64(fz_in_t *in)
{
    uint64_t a = fz_u32(in);

    return a | ((uint64_t)fz_u32(in) << 32);
}

uint32_t fz_below(fz_in_t *in, uint32_t n)
{
    if (n <= 1u) {
        return 0;
    }
    return n <= 256u ? fz_u8(in) % n : fz_u32(in) % n;
}

bool fz_chance(fz_in_t *in, uint32_t percent)
{
    return fz_below(in, 100) < percent;
}

size_t fz_take(fz_in_t *in, void *out, size_t n)
{
    size_t have = in->n - in->at;

    n = n < have ? n : have;
    if (n > 0u) {
        memcpy(out, in->p + in->at, n);
        in->at += n;
    }
    return n;
}

fz_rng_t fz_fork(fz_in_t *in)
{
    fz_rng_t r;

    fz_rng_seed(&r, fz_u16(in));
    return r;
}

size_t fz_strnlen(const char *s, size_t cap)
{
    const char *end = memchr(s, '\0', cap);

    return end == NULL ? cap : (size_t)(end - s);
}

uint8_t *fz_exact(const void *data, size_t len)
{
    uint8_t *p = malloc(len > 0u ? len : 1u);

    if (p == NULL) {
        fputs("fuzz: no memory\n", stderr);
        exit(EXIT_USAGE);
    }
    if (len > 0u) {
        memcpy(p, data, len);
    }
    return p;
}

/* ---- the state of a run ---------------------------------------------- */

static const fz_target_t *g_target;
static uint64_t g_seed = 1;
static volatile uint64_t g_case;
static bool g_verbose;
static bool g_replay; /* one given input: no case number to report */
static const char *g_out_dir = ".";
static uint8_t g_input[INPUT_MAX];
static volatile size_t g_input_len;
/* Set in the child processes of the shrinker: say what failed, print nothing. */
static char *g_signature;
#define SIGNATURE_MAX 128u
static bool g_reported;

/* ---- coverage -------------------------------------------------------- */

#define MAP_BITS 15u
#define MAP_SIZE (1u << MAP_BITS)
static uint8_t g_map[MAP_SIZE] __attribute__((aligned(8)));
static uint8_t g_seen[MAP_SIZE] __attribute__((aligned(8)));
static uint32_t g_prev;
static uint32_t g_edges;

/* Called by the instrumented code at the start of every basic block. The
 * program is linked at a fixed address, so the same code gives the same map. */
__attribute__((no_sanitize("address", "undefined"))) void __sanitizer_cov_trace_pc(void);
void __sanitizer_cov_trace_pc(void)
{
    uint64_t pc = (uint64_t)(uintptr_t)__builtin_return_address(0);
    uint32_t here = (uint32_t)((pc * UINT64_C(0x9E3779B97F4A7C15)) >> (64u - MAP_BITS));
    uint32_t i = here ^ g_prev;

    if (g_map[i] != 255u) {
        g_map[i]++;
    }
    g_prev = here >> 1;
}

/* How often, in eight steps, one bit each: 1, 2, 3, 4-7, 8-15, 16-31, ... */
static uint8_t bucket(uint8_t n)
{
    return n == 0u     ? 0u
           : n == 1u   ? 1u
           : n == 2u   ? 2u
           : n == 3u   ? 4u
           : n < 8u    ? 8u
           : n < 16u   ? 16u
           : n < 32u   ? 32u
           : n < 128u  ? 64u
                       : 128u;
}

/* True when the case just run went somewhere new. */
static bool new_coverage(void)
{
    bool found = false;
    size_t w;

    for (w = 0; w < MAP_SIZE; w += 8u) {
        uint64_t any;
        size_t i;

        memcpy(&any, g_map + w, sizeof any);
        if (any == 0u) {
            continue;
        }
        for (i = w; i < w + 8u; i++) {
            uint8_t b = bucket(g_map[i]);

            if ((b & (uint8_t)~g_seen[i]) != 0u) {
                g_edges += g_seen[i] == 0u ? 1u : 0u;
                g_seen[i] = (uint8_t)(g_seen[i] | b);
                found = true;
            }
        }
    }
    return found;
}

/* ---- the report ------------------------------------------------------ */

/* Only async-signal-safe calls: this also runs when a sanitizer aborts. */
static void say_raw(const char *s)
{
    ssize_t n = write(STDERR_FILENO, s, strlen(s));

    (void)n;
}

static void say_u64(uint64_t v)
{
    char d[21];
    size_t i = sizeof d - 1u;

    d[i] = '\0';
    do {
        d[--i] = (char)('0' + (char)(v % 10u));
        v /= 10u;
    } while (v != 0u);
    say_raw(d + i);
}

static void report(void)
{
    static const char hex[] = "0123456789abcdef";
    static char line[2u * INPUT_MAX + 2u];
    static char path[512];
    size_t n = g_input_len;
    size_t i;
    int fd;

    if (g_reported || g_target == NULL) {
        return;
    }
    g_reported = true;
    say_raw("\nFAILED target ");
    say_raw(g_target->name);
    if (!g_replay) {
        say_raw(" seed ");
        say_u64(g_seed);
        say_raw(" case ");
        say_u64(g_case);
    }
    say_raw(" length ");
    say_u64(n);
    say_raw("\ninput ");
    for (i = 0; i < n; i++) {
        line[2u * i] = hex[g_input[i] >> 4];
        line[2u * i + 1u] = hex[g_input[i] & 15u];
    }
    line[2u * n] = '\n';
    line[2u * n + 1u] = '\0';
    say_raw(line);
    if (g_replay) {
        return;
    }
    i = strlen(g_out_dir);
    if (i + 40u + strlen(g_target->name) < sizeof path) {
        memcpy(path, g_out_dir, i);
        memcpy(path + i, "/failed-", 8);
        strcpy(path + i + 8u, g_target->name);
        strcat(path, ".bin");
        fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            if (write(fd, g_input, n) == (ssize_t)n) {
                say_raw("written to ");
                say_raw(path);
                say_raw("\n");
            }
            (void)close(fd);
        }
    }
}

static void on_abort(int sig)
{
    (void)sig;
    if (g_signature != NULL) {
        if (g_signature[0] == '\0') {
            strcpy(g_signature, "sanitizer");
        }
        _exit(EXIT_FOUND);
    }
    report();
    _exit(EXIT_FOUND);
}

static void on_timer(int sig)
{
    static uint64_t last = UINT64_MAX;

    (void)sig;
    if (last == g_case) {
        if (g_signature != NULL) {
            strcpy(g_signature, "hang");
            _exit(EXIT_FOUND);
        }
        say_raw("\nHANG: one case runs for more than 10 s of processor time\n");
        report();
        _exit(EXIT_FOUND);
    }
    last = g_case;
}

_Noreturn void fz_fail(const char *file, int line, const char *fmt, ...)
{
    const char *name = strrchr(file, '/');
    va_list ap;

    name = name == NULL ? file : name + 1;
    if (g_signature != NULL) {
        snprintf(g_signature, SIGNATURE_MAX, "%s:%d", name, line);
        _exit(EXIT_FOUND);
    }
    fflush(stdout);
    fprintf(stderr, "\n%s:%d: ", name, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
    report();
    _exit(EXIT_FOUND);
}

#define KNOWN_MAX 16u
static const char *g_known[KNOWN_MAX];
static size_t g_known_len;

bool fz_known(const char *id)
{
    size_t i;

    for (i = 0; i < g_known_len; i++) {
        if (strcmp(g_known[i], id) == 0) {
            return true;
        }
    }
    return false;
}

void fz_say(const char *fmt, ...)
{
    va_list ap;

    if (!g_verbose) {
        return;
    }
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

/* ---- the corpus ------------------------------------------------------ */

typedef struct {
    uint8_t *data;
    size_t len;
} entry_t;

static entry_t g_corpus[CORPUS_MAX];
static size_t g_corpus_len;
static size_t g_corpus_bytes;

static bool keep(const uint8_t *data, size_t len)
{
    if (g_corpus_len == CORPUS_MAX || g_corpus_bytes + len > CORPUS_BYTES) {
        return false;
    }
    g_corpus[g_corpus_len].data = fz_exact(data, len);
    g_corpus[g_corpus_len].len = len;
    g_corpus_len++;
    g_corpus_bytes += len;
    return true;
}

void fz_seed(const void *data, size_t len)
{
    (void)keep(data, len < g_target->max_len ? len : g_target->max_len);
}

void fz_seed_text(const char *text)
{
    fz_seed(text, strlen(text));
}

/* ---- one case -------------------------------------------------------- */

static void run_input(const uint8_t *data, size_t len)
{
    uint8_t *copy;

    len = len < INPUT_MAX ? len : INPUT_MAX;
    memmove(g_input, data, len);
    g_input_len = len;
    g_prev = 0;
    copy = fz_exact(g_input, len);
    g_target->run(copy, len);
    free(copy);
}

/* Make the next input from the corpus. Returns its length. */
static size_t invent(fz_rng_t *r, uint8_t *buf)
{
    size_t cap = g_target->max_len;
    const entry_t *e;
    size_t len;

    if (g_corpus_len == 0u || fz_rnd(r, 50) == 0u) { /* from nothing */
        size_t i;

        len = fz_rnd(r, (uint32_t)(fz_rnd(r, 4) == 0u ? cap : (cap < 200u ? cap : 200u)) + 1u);
        for (i = 0; i < len; i++) {
            buf[i] = (uint8_t)fz_rnd(r, 256);
        }
        return len;
    }
    /* Half of the time one of the newest, which got further than the others. */
    if (g_corpus_len > 32u && fz_rnd(r, 2) != 0u) {
        e = &g_corpus[g_corpus_len - 1u - fz_rnd(r, 32)];
    } else {
        e = &g_corpus[fz_rnd(r, (uint32_t)g_corpus_len)];
    }
    len = e->len < cap ? e->len : cap;
    memcpy(buf, e->data, len);
    if (fz_rnd(r, 8) == 0u) { /* the end of another one behind it */
        size_t cut = fz_rnd(r, (uint32_t)len + 1u);
        size_t from;
        size_t n;

        e = &g_corpus[fz_rnd(r, (uint32_t)g_corpus_len)];
        from = fz_rnd(r, (uint32_t)e->len + 1u);
        n = e->len - from;
        n = n < cap - cut ? n : cap - cut;
        memcpy(buf + cut, e->data + from, n);
        len = cut + n;
    }
    return fz_mutate(r, buf, len, cap, g_target->kind);
}

/* ---- files ----------------------------------------------------------- */

static int hex_digit(int c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/* Reads hexadecimal digits; stops at anything else. */
static size_t unhex(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;

    while (n < cap && hex_digit(s[0]) >= 0 && hex_digit(s[1]) >= 0) {
        out[n++] = (uint8_t)(hex_digit(s[0]) * 16 + hex_digit(s[1]));
        s += 2;
    }
    return n;
}

/* A corpus file: one input per line in hexadecimal; "#" begins a comment. */
static bool load_corpus(const char *path)
{
    static char line[2u * INPUT_MAX + 64u];
    static uint8_t buf[INPUT_MAX];
    FILE *f = fopen(path, "r");

    if (f == NULL) {
        fprintf(stderr, "fuzz: cannot read %s: %s\n", path, strerror(errno));
        return false;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        if (line[0] != '#' && line[0] != '\n') {
            fz_seed(buf, unhex(line, buf, sizeof buf));
        }
    }
    fclose(f);
    return true;
}

/* The smallest inputs that together reach every edge the corpus reaches. */
static bool save_corpus(const char *path)
{
    FILE *f = fopen(path, "w");
    size_t i;
    size_t k;
    size_t kept = 0;

    if (f == NULL) {
        fprintf(stderr, "fuzz: cannot write %s: %s\n", path, strerror(errno));
        return false;
    }
    for (i = 1; i < g_corpus_len; i++) { /* by length: insertion sort */
        entry_t e = g_corpus[i];

        for (k = i; k > 0u && g_corpus[k - 1u].len > e.len; k--) {
            g_corpus[k] = g_corpus[k - 1u];
        }
        g_corpus[k] = e;
    }
    memset(g_seen, 0, sizeof g_seen);
    g_edges = 0;
    fprintf(f, "# %s: inputs that together take every path the fuzzer has found\n",
            g_target->name);
    for (i = 0; i < g_corpus_len; i++) {
        uint32_t before = g_edges;

        memset(g_map, 0, sizeof g_map);
        run_input(g_corpus[i].data, g_corpus[i].len);
        (void)new_coverage();
        if (g_edges == before) {
            continue; /* no new edge, only other counts */
        }
        for (k = 0; k < g_corpus[i].len; k++) {
            fprintf(f, "%02x", g_corpus[i].data[k]);
        }
        fputc('\n', f);
        kept++;
    }
    fclose(f);
    printf("corpus: %zu of %zu inputs written, %u edges\n", kept, g_corpus_len, g_edges);
    return true;
}

/* ---- shrinking ------------------------------------------------------- */

/* Runs an input in a child process. True when it fails in the same way. */
static bool fails_like(const uint8_t *data, size_t len, char *shared, const char *want)
{
    pid_t pid;
    int status = 0;

    shared[0] = '\0';
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        int fd = open("/dev/null", O_WRONLY);

        if (fd >= 0) {
            (void)dup2(fd, STDERR_FILENO);
            (void)dup2(fd, STDOUT_FILENO);
        }
        g_signature = shared;
        run_input(data, len);
        _exit(0);
    }
    if (pid < 0 || waitpid(pid, &status, 0) != pid) {
        return false;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        return false;
    }
    return want == NULL || strcmp(shared, want) == 0;
}

static int shrink(uint8_t *buf, size_t len)
{
    char *shared = mmap(NULL, SIGNATURE_MAX, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS,
                        -1, 0);
    static uint8_t trial[INPUT_MAX];
    char want[SIGNATURE_MAX];
    size_t before = len;
    bool smaller = true;
    size_t i;

    if (shared == MAP_FAILED || !fails_like(buf, len, shared, NULL)) {
        fprintf(stderr, "fuzz: this input does not fail\n");
        return EXIT_USAGE;
    }
    memcpy(want, shared, sizeof want);
    want[SIGNATURE_MAX - 1u] = '\0';
    while (smaller) {
        size_t n;

        smaller = false;
        for (n = len / 2u > 0u ? len / 2u : 1u; n > 0u; n /= 2u) {
            for (i = 0; i + n <= len;) {
                memcpy(trial, buf, i);
                memcpy(trial + i, buf + i + n, len - i - n);
                if (fails_like(trial, len - n, shared, want)) {
                    len -= n;
                    memcpy(buf, trial, len);
                    smaller = true;
                } else {
                    i += n;
                }
            }
        }
        for (i = 0; i < len; i++) { /* and simpler bytes */
            uint8_t old = buf[i];

            if (old != 0u) {
                buf[i] = 0;
                if (!fails_like(buf, len, shared, want)) {
                    buf[i] = old;
                }
            }
        }
    }
    printf("shrunk from %zu to %zu bytes, still \"%s\":\n", before, len, want);
    for (i = 0; i < len; i++) {
        printf("%02x", buf[i]);
    }
    putchar('\n');
    return 0;
}

/* ---- the loop -------------------------------------------------------- */

static double seconds(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void progress(double since)
{
    double t = seconds() - since;

    printf("%8.0f s  %12" PRIu64 " cases  %8.0f/s  %5zu inputs kept  %5u edges\n", t, g_case,
           t > 0.0 ? (double)g_case / t : 0.0, g_corpus_len, g_edges);
    fflush(stdout);
}

static void loop(double limit_s, uint64_t limit_cases)
{
    static uint8_t buf[INPUT_MAX];
    double start = seconds();
    double next = start + 60.0;
    size_t first = g_corpus_len;
    size_t i;
    fz_rng_t r;

    fz_rng_seed(&r, g_seed);
    printf("target %s, seed %" PRIu64 ": %s\n", g_target->name, g_seed, g_target->about);
    for (i = 0; i < first; i++) { /* the seeds themselves */
        g_case++;
        memset(g_map, 0, sizeof g_map);
        run_input(g_corpus[i].data, g_corpus[i].len);
        (void)new_coverage();
    }
    progress(start);
    while (limit_cases == 0u || g_case < limit_cases) {
        size_t len = invent(&r, buf);

        g_case++;
        memset(g_map, 0, sizeof g_map);
        run_input(buf, len);
        if (new_coverage()) {
            (void)keep(g_input, g_input_len);
        }
        if ((g_case & 31u) == 0u) {
            double t = seconds();

            if (limit_s > 0.0 && t - start >= limit_s) {
                break;
            }
            if (t >= next) {
                progress(start);
                next = t + 60.0;
            }
        }
    }
    progress(start);
    printf("OK target %s seed %" PRIu64 " cases %" PRIu64 " seconds %.0f edges %u\n",
           g_target->name, g_seed, g_case, seconds() - start, g_edges);
}

/* ---- main ------------------------------------------------------------ */

static const fz_target_t *const TABLES[] = {
    fz_text_targets,  fz_flash_targets,
#ifndef FUZZ_WITHOUT_LINK
    fz_link_targets,
#endif
    fz_logic_targets, fz_output_targets,
};

static const fz_target_t *find_target(const char *name, bool list)
{
    size_t i;
    const fz_target_t *t;

    for (i = 0; i < sizeof TABLES / sizeof TABLES[0]; i++) {
        for (t = TABLES[i]; t->name != NULL; t++) {
            if (list) {
                printf("%-10s %s\n", t->name, t->about);
            } else if (strcmp(t->name, name) == 0) {
                return t;
            }
        }
    }
    return NULL;
}

static int usage(void)
{
    fputs("fuzz -L                      list the targets\n"
          "fuzz -t TARGET [options]     run one\n"
          "  -s SEED      seed (1)            -T SECONDS   stop after this time\n"
          "  -n CASES     stop after so many  -c FILE      more seeds, hexadecimal lines\n"
          "  -w FILE      write the corpus    -o DIR       where a failing input goes (.)\n"
          "  -f FILE      replay this input   -x HEX       replay this input\n"
          "  -k ID        pass over this known finding (may be given often)\n"
          "  -v           replay: tell every step\n"
          "  -m           with -f or -x: make the input smaller\n",
          stderr);
    return EXIT_USAGE;
}

static void catch_signals(void)
{
    struct sigaction sa;
    struct itimerval every = { { HANG_S, 0 }, { HANG_S, 0 } };

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_abort;
    (void)sigaction(SIGABRT, &sa, NULL);
    sa.sa_handler = on_timer;
    sa.sa_flags = SA_RESTART;
    (void)sigaction(SIGVTALRM, &sa, NULL);
    (void)setitimer(ITIMER_VIRTUAL, &every, NULL);
}

int main(int argc, char **argv)
{
    static uint8_t given[INPUT_MAX];
    size_t given_len = 0;
    const char *save = NULL;
    const char *corpus[8];
    size_t corpora = 0;
    double limit_s = 0.0;
    uint64_t limit_cases = 0;
    bool small = false;
    size_t i;
    int c;

    while ((c = getopt(argc, argv, "Lt:s:T:n:c:w:o:f:x:k:vm")) != -1) {
        switch (c) {
        case 'L':
            (void)find_target("", true);
            return 0;
        case 't': g_target = find_target(optarg, false); break;
        case 's': g_seed = strtoull(optarg, NULL, 0); break;
        case 'T': limit_s = strtod(optarg, NULL); break;
        case 'n': limit_cases = strtoull(optarg, NULL, 0); break;
        case 'c':
            if (corpora < sizeof corpus / sizeof corpus[0]) {
                corpus[corpora++] = optarg;
            }
            break;
        case 'w': save = optarg; break;
        case 'o': g_out_dir = optarg; break;
        case 'f': {
            FILE *f = fopen(optarg, "rb");

            if (f == NULL) {
                perror(optarg);
                return EXIT_USAGE;
            }
            given_len = fread(given, 1, sizeof given, f);
            fclose(f);
            g_replay = true;
            break;
        }
        case 'x':
            given_len = unhex(optarg, given, sizeof given);
            g_replay = true;
            break;
        case 'k':
            if (g_known_len < KNOWN_MAX) {
                g_known[g_known_len++] = optarg;
            }
            break;
        case 'v': g_verbose = true; break;
        case 'm': small = true; break;
        default: return usage();
        }
    }
    if (g_target == NULL || (small && !g_replay)) {
        return usage();
    }
    catch_signals();
    if (small) {
        return shrink(given, given_len);
    }
    if (g_replay) {
        run_input(given, given_len);
        printf("OK target %s: this input passes\n", g_target->name);
        return 0;
    }
    if (g_target->seeds != NULL) {
        g_target->seeds();
    }
    for (i = 0; i < corpora; i++) {
        if (!load_corpus(corpus[i])) {
            return EXIT_USAGE;
        }
    }
    if (limit_s <= 0.0 && limit_cases == 0u) {
        limit_s = 60.0;
    }
    loop(limit_s, limit_cases);
    return save == NULL || save_corpus(save) ? 0 : EXIT_USAGE;
}

#endif /* FUZZ_MUTATORS_ONLY */
