/*
 * sb_json.h - a small strict JSON reader and writer for the device link.
 *
 * It handles what protocol.md needs and nothing more: one JSON object per
 * message, with string, integer, boolean and null fields and (in "ready")
 * objects one level down. Values of unknown fields may be any valid JSON and
 * are skipped.
 *
 * Reading is two steps:
 *   1. sb_json_parse_object() checks the WHOLE document strictly, once:
 *      RFC 8259 grammar, top level must be an object, valid UTF-8 (no
 *      overlong forms, no surrogates, nothing above U+10FFFF), escapes valid
 *      (a \uD800-\uDBFF escape must be followed by a \uDC00-\uDFFF escape),
 *      nesting at most SB_JSON_MAX_DEPTH, no duplicate keys in any object
 *      (compared after unescaping, so "t" and "\u0074" are the same key), no
 *      byte-order mark, nothing but white space after the closing brace.
 *   2. The getters then read single fields out of the checked text.
 * Nothing is allocated and nothing is copied except by sb_json_get_string().
 * No function is recursive: nesting is tracked in a small fixed array.
 * Every scan is bounded by the document length, so the getters stay inside
 * the buffer even if they are handed a value that was never checked.
 *
 * Cost: the duplicate-key check walks the earlier members of the same object
 * for each key, so the worst case is quadratic in the document size. The
 * link caps documents at 4096 bytes and only parses a frame after its HMAC
 * tag has been accepted (handshake texts are capped at 512 bytes).
 */
#ifndef SB_JSON_H
#define SB_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Deepest nesting accepted: the top object is depth 1. */
#define SB_JSON_MAX_DEPTH 8u

/* Largest integer accepted: 2^53 - 1, the JSON interoperability limit. */
#define SB_JSON_MAX_UINT UINT64_C(9007199254740991)

typedef enum {
    SB_JSON_INVALID = 0,
    SB_JSON_OBJECT,
    SB_JSON_ARRAY,
    SB_JSON_STRING,
    SB_JSON_NUMBER,
    SB_JSON_TRUE,
    SB_JSON_FALSE,
    SB_JSON_NULL
} sb_json_type_t;

/* One value inside a checked document: its first byte and its length. */
typedef struct {
    const uint8_t *p;
    size_t len;
} sb_json_val_t;

/*
 * Check a whole document. On success *root is the top-level object and the
 * function returns true. On any fault it returns false and *root is empty.
 */
bool sb_json_parse_object(const uint8_t *doc, size_t len, sb_json_val_t *root);

sb_json_type_t sb_json_type(sb_json_val_t v);

/*
 * Find a member of an object by its key (plain ASCII, NUL-terminated).
 * Returns false if obj is not an object or has no such member.
 */
bool sb_json_object_get(sb_json_val_t obj, const char *key, sb_json_val_t *out);

/*
 * Copy a string value, unescaped, as UTF-8 with a terminating NUL.
 * Fails (returns false, out[0] = 0) if v is not a string, if the text and
 * its NUL do not fit in cap bytes, or if the string contains U+0000 (which a
 * C string cannot carry). *bytes gets the length without the NUL and *chars
 * the number of Unicode code points; either pointer may be NULL.
 */
bool sb_json_get_string(sb_json_val_t v, char *out, size_t cap, size_t *bytes, size_t *chars);

/*
 * Read a non-negative integer no larger than max (and never larger than
 * SB_JSON_MAX_UINT). Fails for anything that is not written as a plain
 * integer: a minus sign, a fraction, an exponent, a leading zero.
 */
bool sb_json_get_uint(sb_json_val_t v, uint64_t max, uint64_t *out);

/* Read true or false. Fails for any other value. */
bool sb_json_get_bool(sb_json_val_t v, bool *out);

/* ---- writer --------------------------------------------------------- */

/*
 * Writes one flat JSON object into a caller buffer with no white space:
 *     {"t":"ack","msg":7}
 * Members appear in the order they are added. Any failure (no room, a
 * string that is not valid UTF-8 or contains U+0000) is remembered:
 * sb_json_w_finish() then returns 0 and the buffer holds an empty string.
 */
typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    bool ok;
    bool first;
} sb_json_writer_t;

void sb_json_w_begin(sb_json_writer_t *w, char *buf, size_t cap);
void sb_json_w_string(sb_json_writer_t *w, const char *key, const char *value);
void sb_json_w_uint(sb_json_writer_t *w, const char *key, uint64_t value);
void sb_json_w_int(sb_json_writer_t *w, const char *key, int64_t value);
void sb_json_w_bool(sb_json_writer_t *w, const char *key, bool value);
/* Closes the object. Returns its length without the NUL, or 0 on failure. */
size_t sb_json_w_finish(sb_json_writer_t *w);

/*
 * True when s[0..len) is well-formed UTF-8 without U+0000. *chars (may be
 * NULL) gets the number of code points.
 */
bool sb_json_utf8_valid(const char *s, size_t len, size_t *chars);

#ifdef __cplusplus
}
#endif

#endif /* SB_JSON_H */
