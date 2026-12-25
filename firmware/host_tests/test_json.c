/*
 * test_json.c - the strict JSON reader and writer (sb_json).
 *
 * Accept and reject lists follow RFC 8259. The hostile cases the link must
 * survive are here: deep nesting, huge numbers, bad UTF-8, duplicate keys,
 * truncation at every byte.
 */
#include "sb_json.h"
#include "sb_test.h"

#include <stdlib.h>

static bool parses(const char *s)
{
    sb_json_val_t root;

    return sb_json_parse_object((const uint8_t *)s, strlen(s), &root);
}

static bool parses_n(const char *s, size_t n)
{
    sb_json_val_t root;

    return sb_json_parse_object((const uint8_t *)s, n, &root);
}

/* Parse s (must be valid) and fetch a member. */
static bool member(const char *s, const char *key, sb_json_val_t *v)
{
    sb_json_val_t root;

    if (!sb_json_parse_object((const uint8_t *)s, strlen(s), &root)) {
        return false;
    }
    return sb_json_object_get(root, key, v);
}

SB_TEST(accepts_valid_objects)
{
    static const char *const good[] = {
        "{}",
        " {} ",
        "\t\r\n{\t\r\n}\t\r\n",
        "{\"t\":\"x\"}",
        "{ \"t\" : \"x\" , \"n\" : 1 }",
        "{\"a\":0,\"b\":-0,\"c\":1.5,\"d\":-1.5e+10,\"e\":1E-2,\"f\":1e5,\"g\":123456789012345678901234567890}",
        "{\"a\":true,\"b\":false,\"c\":null}",
        "{\"a\":[],\"b\":[1,2,3],\"c\":[[],[[]],{}],\"d\":{\"x\":{\"y\":[null]}}}",
        "{\"a\":\"\",\"b\":\"\\\"\\\\\\/\\b\\f\\n\\r\\t\",\"c\":\"\\u0041\\u00e9\\u20B9\"}",
        "{\"a\":\"\\ud83d\\ude00\"}",           /* a surrogate pair */
        "{\"a\":\"\xe2\x82\xb9 125\"}",         /* raw UTF-8: the rupee sign */
        "{\"a\":\"\xf0\x9f\x98\x80\"}",         /* raw 4-byte UTF-8 */
        "{\"\":1}",                             /* an empty key is legal */
        "{\"a\":{\"a\":{\"a\":1}}}",            /* same key at different levels */
        "{\"a\":[{\"k\":1},{\"k\":2}]}",        /* same key in sibling objects */
        "{\"a\":\"\x7f\"}",                     /* DEL needs no escape */
        "{\"a\":\"\\u0000\"}",                  /* valid JSON; get_string refuses it */
    };
    size_t i;

    for (i = 0; i < sizeof good / sizeof good[0]; i++) {
        if (!SB_CHECK(parses(good[i]))) {
            printf("    rejected: %s\n", good[i]);
        }
    }
}

SB_TEST(rejects_invalid_documents)
{
    static const char *const bad[] = {
        "",
        " ",
        "null",
        "1",
        "\"t\"",
        "[]",
        "[{\"t\":\"x\"}]",                 /* the top level must be an object */
        "{",
        "}",
        "{]",
        "{\"a\"}",
        "{\"a\":}",
        "{\"a\":1,}",                      /* trailing comma */
        "{,\"a\":1}",
        "{\"a\":1 \"b\":2}",               /* missing comma */
        "{\"a\" 1}",                       /* missing colon */
        "{\"a\":1}}",
        "{\"a\":1}{}",
        "{\"a\":1} x",
        "{\"a\":1}\x00",                   /* (length passed below is strlen: same as valid) */
        "{a:1}",                           /* unquoted key */
        "{'a':1}",
        "{\"a\":'x'}",
        "{1:1}",
        "{\"a\":[1,]}",
        "{\"a\":[,1]}",
        "{\"a\":[1 2]}",
        "{\"a\":[1}",
        "{\"a\":{\"b\":1]}",
        "{\"a\":[1:2]}",                   /* a colon inside an array */
        "{\"a\":{\"b\",1}}",               /* a comma where a colon belongs */
        "{\"a\":01}",                      /* leading zero */
        "{\"a\":-}",
        "{\"a\":+1}",
        "{\"a\":.5}",
        "{\"a\":1.}",
        "{\"a\":1e}",
        "{\"a\":1e+}",
        "{\"a\":0x10}",
        "{\"a\":1_000}",
        "{\"a\":NaN}",
        "{\"a\":Infinity}",
        "{\"a\":-Infinity}",
        "{\"a\":True}",
        "{\"a\":tru}",
        "{\"a\":nul}",
        "{\"a\":truex}",
        "{\"a\":\"x}",                     /* unterminated string */
        "{\"a\":\"\\x41\"}",               /* bad escape */
        "{\"a\":\"\\u12\"}",
        "{\"a\":\"\\u12G4\"}",
        "{\"a\":\"\\ud83d\"}",             /* high surrogate alone */
        "{\"a\":\"\\ud83dx\"}",
        "{\"a\":\"\\ud83d\\u0041\"}",      /* high surrogate, then not a low one */
        "{\"a\":\"\\ude00\"}",             /* low surrogate alone */
        "{\"a\":\"\x01\"}",                /* raw control character */
        "{\"a\":\"line\nbreak\"}",
        "{\"a\":\"tab\there\"}",
        "{\"a\":1,\"a\":2}",               /* duplicate key */
        "{\"a\":1,\"b\":2,\"a\":3}",
        "{\"t\":\"x\",\"\\u0074\":\"y\"}", /* duplicate after unescaping */
        "{\"a\":{\"k\":1,\"k\":2}}",       /* duplicate in a nested object */
        "{\"a\":[{\"k\":1,\"k\":2}]}",
        "{\"a\":1}//",                     /* comments are not JSON */
        "/**/{\"a\":1}",
        "\xef\xbb\xbf{\"a\":1}",           /* byte-order mark */
    };
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        if (strcmp(bad[i], "{\"a\":1}") == 0) {
            continue; /* the embedded-NUL case is tested by length below */
        }
        if (!SB_CHECK(!parses(bad[i]))) {
            printf("    accepted: %s\n", bad[i]);
        }
    }
    /* A NUL byte, or anything else, after the object. */
    SB_CHECK(!parses_n("{\"a\":1}\0", 8));
    SB_CHECK(!parses_n("{\"a\":1}\0{}", 10));
    SB_CHECK(!parses_n("{\"a\":\"x\0y\"}", 11));
    SB_CHECK(!sb_json_parse_object(NULL, 5, &(sb_json_val_t){ 0 }));
    SB_CHECK(!sb_json_parse_object((const uint8_t *)"{}", 2, NULL));
    SB_CHECK(!sb_json_parse_object((const uint8_t *)"{}", 0, &(sb_json_val_t){ 0 }));
}

SB_TEST(rejects_bad_utf8)
{
    static const char *const bad[] = {
        "\x80",             /* a continuation byte on its own */
        "\xbf",
        "\xc0\x80",         /* overlong NUL */
        "\xc1\xbf",         /* overlong */
        "\xc2",             /* truncated 2-byte */
        "\xc2\x41",
        "\xe0\x80\x80",     /* overlong 3-byte */
        "\xe0\x9f\xbf",     /* overlong 3-byte */
        "\xe2\x82",         /* truncated 3-byte */
        "\xed\xa0\x80",     /* U+D800, a surrogate */
        "\xed\xbf\xbf",     /* U+DFFF */
        "\xf0\x80\x80\x80", /* overlong 4-byte */
        "\xf0\x8f\xbf\xbf",
        "\xf0\x9f\x98",     /* truncated 4-byte */
        "\xf4\x90\x80\x80", /* above U+10FFFF */
        "\xf5\x80\x80\x80",
        "\xf8\x88\x80\x80\x80", /* 5-byte form */
        "\xfe",
        "\xff",
    };
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char doc[64];

        /* in a value */
        snprintf(doc, sizeof doc, "{\"a\":\"x%sy\"}", bad[i]);
        SB_CHECK(!parses(doc));
        /* in a key */
        snprintf(doc, sizeof doc, "{\"k%s\":1}", bad[i]);
        SB_CHECK(!parses(doc));
        /* at the very end of a string */
        snprintf(doc, sizeof doc, "{\"a\":\"%s\"}", bad[i]);
        SB_CHECK(!parses(doc));
        SB_CHECK(!sb_json_utf8_valid(bad[i], strlen(bad[i]), NULL));
    }
    /* The edges that ARE valid. */
    SB_CHECK(parses("{\"a\":\"\xc2\x80\"}"));         /* U+0080 */
    SB_CHECK(parses("{\"a\":\"\xdf\xbf\"}"));         /* U+07FF */
    SB_CHECK(parses("{\"a\":\"\xe0\xa0\x80\"}"));     /* U+0800 */
    SB_CHECK(parses("{\"a\":\"\xed\x9f\xbf\"}"));     /* U+D7FF */
    SB_CHECK(parses("{\"a\":\"\xee\x80\x80\"}"));     /* U+E000 */
    SB_CHECK(parses("{\"a\":\"\xef\xbf\xbf\"}"));     /* U+FFFF */
    SB_CHECK(parses("{\"a\":\"\xf0\x90\x80\x80\"}")); /* U+10000 */
    SB_CHECK(parses("{\"a\":\"\xf4\x8f\xbf\xbf\"}")); /* U+10FFFF */
}

/* RFC 8259: U+0000 to U+001F must be escaped inside a string. Every one. */
SB_TEST(every_raw_control_character_is_rejected)
{
    sb_json_val_t root, v;
    uint8_t doc[16];
    char out[8];
    unsigned c;

    for (c = 0; c < 0x20u; c++) {
        memcpy(doc, "{\"a\":\"x?y\"}", 11);
        doc[7] = (uint8_t)c;
        if (sb_json_parse_object(doc, 11, &root)) {
            SB_FAIL("a raw control character inside a string was accepted");
            printf("    0x%02x\n", c);
        }
        memcpy(doc, "{\"?\":1}    ", 11);
        doc[2] = (uint8_t)c;
        SB_CHECK(!sb_json_parse_object(doc, 7, &root)); /* in a key too */
    }
    /* 0x20 and 0x7F are ordinary characters. */
    memcpy(doc, "{\"a\":\"x y\"}", 11);
    SB_CHECK(sb_json_parse_object(doc, 11, &root));
    doc[7] = 0x7F;
    SB_REQUIRE(sb_json_parse_object(doc, 11, &root));
    SB_REQUIRE(sb_json_object_get(root, "a", &v));
    SB_CHECK(sb_json_get_string(v, out, sizeof out, NULL, NULL));
    SB_CHECK_EQ_U((unsigned char)out[1], 0x7F);
}

SB_TEST(nesting_limit)
{
    char doc[512];
    unsigned depth;

    /* {"a":{"a":{ ... }}} with `depth` objects in all. */
    for (depth = 1; depth <= SB_JSON_MAX_DEPTH + 4u; depth++) {
        size_t n = 0;
        unsigned i;

        for (i = 1; i < depth; i++) {
            n += (size_t)snprintf(doc + n, sizeof doc - n, "{\"a\":");
        }
        n += (size_t)snprintf(doc + n, sizeof doc - n, "{}");
        for (i = 1; i < depth; i++) {
            doc[n++] = '}';
        }
        doc[n] = '\0';
        SB_CHECK_EQ_I(parses(doc), depth <= SB_JSON_MAX_DEPTH);
    }
    /* Arrays count too. */
    SB_CHECK(parses("{\"a\":[[[[[[[1]]]]]]]}"));   /* depth 8 */
    SB_CHECK(!parses("{\"a\":[[[[[[[[1]]]]]]]]}")); /* depth 9 */
}

/* Thousands of opening brackets must be refused quickly and safely. */
SB_TEST(hostile_deep_nesting)
{
    static char doc[4097];
    size_t i;

    memset(doc, '[', sizeof doc - 1);
    memcpy(doc, "{\"a\":", 5);
    doc[sizeof doc - 1] = '\0';
    SB_CHECK(!parses(doc));
    memset(doc, '{', sizeof doc - 1);
    SB_CHECK(!parses(doc));
    for (i = 0; i + 5 < sizeof doc - 1; i += 5) {
        memcpy(doc + i, "{\"a\":", 5);
    }
    SB_CHECK(!parses(doc));
    /* Balanced but too deep. */
    memset(doc, '[', 2048);
    memset(doc + 2048, ']', 2048);
    memcpy(doc, "{\"a\":", 5);
    doc[4095] = '}';
    SB_CHECK(!parses(doc));
}

SB_TEST(every_truncation_is_rejected)
{
    static const char doc[] =
        "{\"t\":\"sale.paid\",\"msg\":7,\"sale\":\"s_01\",\"ref\":\"00112233aabbccdd\","
        "\"amount\":12550,\"late\":false,\"age\":1,\"x\":[1,{\"y\":null}],\"p\":\"\\u20b9\\n\"}";
    size_t n = sizeof doc - 1;
    size_t i;

    SB_CHECK(parses_n(doc, n));
    for (i = 0; i < n; i++) {
        if (!SB_CHECK(!parses_n(doc, i))) {
            printf("    accepted a %zu-byte prefix\n", i);
        }
    }
}

SB_TEST(object_get_finds_members)
{
    static const char doc[] =
        " { \"t\" : \"ready\" , \"n\" : 42 , \"o\" : { \"t\" : \"inner\" , \"z\" : [ 1 , { \"t\" : 9 } ] } , "
        "\"s\" : \"a,b:c}\\\"]\" , \"b\" : true , \"z\" : null , \"\\u0065sc\" : 7 } ";
    sb_json_val_t root, v, inner;
    char buf[32];
    uint64_t u = 0;
    bool b = false;

    SB_REQUIRE(sb_json_parse_object((const uint8_t *)doc, sizeof doc - 1, &root));
    SB_CHECK_EQ_I(sb_json_type(root), SB_JSON_OBJECT);

    SB_REQUIRE(sb_json_object_get(root, "t", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_CHECK_STR(buf, "ready"); /* the outer "t", not the inner ones */

    SB_REQUIRE(sb_json_object_get(root, "n", &v));
    SB_CHECK(sb_json_get_uint(v, 100, &u));
    SB_CHECK_EQ_U(u, 42);

    SB_REQUIRE(sb_json_object_get(root, "o", &inner));
    SB_CHECK_EQ_I(sb_json_type(inner), SB_JSON_OBJECT);
    SB_REQUIRE(sb_json_object_get(inner, "t", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_CHECK_STR(buf, "inner");
    SB_REQUIRE(sb_json_object_get(inner, "z", &v));
    SB_CHECK_EQ_I(sb_json_type(v), SB_JSON_ARRAY);
    SB_CHECK(!sb_json_object_get(v, "t", &v)); /* not an object */

    /* Structural characters inside a string do not confuse the scan. */
    SB_REQUIRE(sb_json_object_get(root, "s", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_CHECK_STR(buf, "a,b:c}\"]");

    SB_REQUIRE(sb_json_object_get(root, "b", &v));
    SB_CHECK(sb_json_get_bool(v, &b));
    SB_CHECK(b);
    SB_REQUIRE(sb_json_object_get(root, "z", &v));
    SB_CHECK_EQ_I(sb_json_type(v), SB_JSON_NULL);

    /* A key written with an escape is found by its plain name. */
    SB_REQUIRE(sb_json_object_get(root, "esc", &v));
    SB_CHECK(sb_json_get_uint(v, 100, &u));
    SB_CHECK_EQ_U(u, 7);

    SB_CHECK(!sb_json_object_get(root, "missing", &v));
    SB_CHECK(!sb_json_object_get(root, "", &v));
    SB_CHECK(!sb_json_object_get(root, "T", &v)); /* keys are case-sensitive */
    SB_CHECK(!sb_json_object_get(root, "tt", &v));
    SB_CHECK(!sb_json_object_get(root, NULL, &v));
    SB_CHECK(!sb_json_object_get(root, "t", NULL));
    SB_CHECK(member("{}", "t", &v) == false);
}

SB_TEST(get_uint_is_strict)
{
    static const struct { const char *text; uint64_t max; bool ok; uint64_t want; } cases[] = {
        { "0", 10, true, 0 },
        { "7", 10, true, 7 },
        { "10", 10, true, 10 },
        { "11", 10, false, 0 },
        { "12550", 10000000, true, 12550 },
        { "10000000", 10000000, true, 10000000 },
        { "10000001", 10000000, false, 0 },
        { "9007199254740991", UINT64_MAX, true, UINT64_C(9007199254740991) }, /* 2^53 - 1 */
        { "9007199254740992", UINT64_MAX, false, 0 },                         /* 2^53 */
        { "18446744073709551615", UINT64_MAX, false, 0 },
        { "18446744073709551616", UINT64_MAX, false, 0 },
        { "99999999999999999999999999999999999999", UINT64_MAX, false, 0 },
        { "-1", 10, false, 0 },
        { "-0", 10, false, 0 },
        { "1.0", 10, false, 0 },
        { "1e1", 100, false, 0 },
        { "1E1", 100, false, 0 },
        { "0.5", 10, false, 0 },
        { "0e0", 10, false, 0 },
        { "\"5\"", 10, false, 0 },
        { "true", 10, false, 0 },
        { "null", 10, false, 0 },
        { "[5]", 10, false, 0 },
        { "{}", 10, false, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char doc[96];
        sb_json_val_t v;
        uint64_t got = 99;

        snprintf(doc, sizeof doc, "{\"n\":%s}", cases[i].text);
        SB_REQUIRE(member(doc, "n", &v));
        if (!SB_CHECK_EQ_I(sb_json_get_uint(v, cases[i].max, &got), cases[i].ok)) {
            printf("    case: %s\n", cases[i].text);
        }
        SB_CHECK_EQ_U(got, cases[i].want);
    }
    SB_CHECK(!sb_json_get_uint((sb_json_val_t){ NULL, 0 }, 10, &(uint64_t){ 0 }));
    SB_CHECK(!sb_json_get_uint((sb_json_val_t){ (const uint8_t *)"5", 1 }, 10, NULL));
}

SB_TEST(get_bool_is_strict)
{
    static const struct { const char *text; bool ok; bool want; } cases[] = {
        { "true", true, true }, { "false", true, false }, { "1", false, false },
        { "0", false, false }, { "\"true\"", false, false }, { "null", false, false },
        { "[true]", false, false },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char doc[64];
        sb_json_val_t v;
        bool got = true;

        snprintf(doc, sizeof doc, "{\"n\":%s}", cases[i].text);
        SB_REQUIRE(member(doc, "n", &v));
        SB_CHECK_EQ_I(sb_json_get_bool(v, &got), cases[i].ok);
        SB_CHECK_EQ_I(got, cases[i].want);
    }
}

SB_TEST(get_string_unescapes_and_counts)
{
    sb_json_val_t v;
    char buf[64];
    size_t bytes = 0, chars = 0;

    SB_REQUIRE(member("{\"s\":\"a\\\"b\\\\c\\/d\\b\\f\\n\\r\\t\"}", "s", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, &bytes, &chars));
    SB_CHECK_STR(buf, "a\"b\\c/d\b\f\n\r\t");
    SB_CHECK_EQ_U(bytes, 12);
    SB_CHECK_EQ_U(chars, 12);

    /* \u escapes become UTF-8: 1, 2, 3 and 4 bytes. */
    SB_REQUIRE(member("{\"s\":\"\\u0041\\u00e9\\u20b9\\ud83d\\ude00\"}", "s", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, &bytes, &chars));
    SB_CHECK_STR(buf, "A\xc3\xa9\xe2\x82\xb9\xf0\x9f\x98\x80");
    SB_CHECK_EQ_U(bytes, 10);
    SB_CHECK_EQ_U(chars, 4);

    /* Raw UTF-8 passes through; characters are code points, not bytes. */
    SB_REQUIRE(member("{\"s\":\"\xe0\xa4\xb0\xe0\xa5\x81\xe0\xa4\xaa\xe0\xa4\xaf\xe0\xa5\x87\"}", "s", &v));
    SB_CHECK(sb_json_get_string(v, buf, sizeof buf, &bytes, &chars));
    SB_CHECK_EQ_U(bytes, 15);
    SB_CHECK_EQ_U(chars, 5);

    /* U+0000 cannot be carried in a C string: refused. */
    SB_REQUIRE(member("{\"s\":\"a\\u0000b\"}", "s", &v));
    memset(buf, 'x', sizeof buf);
    SB_CHECK(!sb_json_get_string(v, buf, sizeof buf, &bytes, &chars));
    SB_CHECK_EQ_U((unsigned char)buf[0], 0);

    /* Not strings. */
    SB_REQUIRE(member("{\"s\":5}", "s", &v));
    SB_CHECK(!sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_REQUIRE(member("{\"s\":null}", "s", &v));
    SB_CHECK(!sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_REQUIRE(member("{\"s\":[\"x\"]}", "s", &v));
    SB_CHECK(!sb_json_get_string(v, buf, sizeof buf, NULL, NULL));
    SB_CHECK(!sb_json_get_string(v, NULL, 10, NULL, NULL));
    SB_CHECK(!sb_json_get_string(v, buf, 0, NULL, NULL));
}

/* The output buffer is never overrun, whatever its size. */
SB_TEST(get_string_respects_capacity)
{
    static const char doc[] = "{\"s\":\"ab\\u20b9\xf0\x9f\x98\x80z\"}"; /* 2+3+4+1 = 10 bytes */
    sb_json_val_t v;
    size_t cap;

    SB_REQUIRE(member(doc, "s", &v));
    for (cap = 1; cap <= 16; cap++) {
        char buf[24];
        bool ok;

        memset(buf, 0x55, sizeof buf);
        ok = sb_json_get_string(v, buf, cap, NULL, NULL);
        SB_CHECK_EQ_I(ok, cap >= 11);
        SB_CHECK_EQ_U((unsigned char)buf[cap], 0x55); /* nothing past cap */
        if (ok) {
            SB_CHECK_EQ_U(strlen(buf), 10);
        } else {
            SB_CHECK_EQ_U((unsigned char)buf[0], 0);
        }
    }
}

SB_TEST(writer_builds_protocol_messages)
{
    char buf[256];
    sb_json_writer_t w;

    sb_json_w_begin(&w, buf, sizeof buf);
    sb_json_w_string(&w, "t", "sale.create");
    sb_json_w_string(&w, "ref", "00112233aabbccdd");
    sb_json_w_uint(&w, "amount", 12550);
    SB_CHECK_EQ_U(sb_json_w_finish(&w), 59);
    SB_CHECK_STR(buf, "{\"t\":\"sale.create\",\"ref\":\"00112233aabbccdd\",\"amount\":12550}");

    sb_json_w_begin(&w, buf, sizeof buf);
    SB_CHECK_EQ_U(sb_json_w_finish(&w), 2);
    SB_CHECK_STR(buf, "{}");

    sb_json_w_begin(&w, buf, sizeof buf);
    sb_json_w_int(&w, "rssi", -67);
    sb_json_w_int(&w, "zero", 0);
    sb_json_w_int(&w, "min", INT64_MIN);
    sb_json_w_int(&w, "max", INT64_MAX);
    sb_json_w_uint(&w, "big", UINT64_MAX);
    sb_json_w_bool(&w, "ok", true);
    sb_json_w_bool(&w, "no", false);
    SB_CHECK(sb_json_w_finish(&w) > 0);
    SB_CHECK_STR(buf, "{\"rssi\":-67,\"zero\":0,\"min\":-9223372036854775808,"
                      "\"max\":9223372036854775807,\"big\":18446744073709551615,"
                      "\"ok\":true,\"no\":false}");
}

SB_TEST(writer_escapes_and_reader_reads_it_back)
{
    static const char nasty[] = "q\"b\\s/\x01\x1f\n\t\x7f \xe2\x82\xb9 \xf0\x9f\x98\x80 end";
    char buf[256];
    char back[64];
    sb_json_writer_t w;
    sb_json_val_t v;
    size_t n;

    sb_json_w_begin(&w, buf, sizeof buf);
    sb_json_w_string(&w, "detail", nasty);
    n = sb_json_w_finish(&w);
    SB_REQUIRE(n > 0);
    SB_CHECK(strstr(buf, "\\u0001") != NULL);
    SB_CHECK(strstr(buf, "\\u001f") != NULL);
    SB_CHECK(strstr(buf, "\\u000a") != NULL);
    SB_CHECK(strstr(buf, "\\\"") != NULL);
    SB_CHECK(strstr(buf, "\\\\") != NULL);
    SB_REQUIRE(member(buf, "detail", &v));
    SB_CHECK(sb_json_get_string(v, back, sizeof back, NULL, NULL));
    SB_CHECK_STR(back, nasty);
}

SB_TEST(writer_fails_cleanly)
{
    char buf[64];
    sb_json_writer_t w;
    size_t cap;

    /* Bad UTF-8 in a value: nothing is produced. */
    sb_json_w_begin(&w, buf, sizeof buf);
    sb_json_w_string(&w, "t", "ok");
    sb_json_w_string(&w, "v", "bad\xff");
    SB_CHECK_EQ_U(sb_json_w_finish(&w), 0);
    SB_CHECK_STR(buf, "");
    sb_json_w_begin(&w, buf, sizeof buf);
    sb_json_w_string(&w, "v", NULL);
    SB_CHECK_EQ_U(sb_json_w_finish(&w), 0);

    /* Every capacity from 0 up: either the whole object or nothing, and
     * never a byte past the capacity. */
    for (cap = 0; cap <= 40; cap++) {
        char small[48];
        size_t n;

        memset(small, 0x55, sizeof small);
        sb_json_w_begin(&w, small, cap);
        sb_json_w_string(&w, "t", "ack");
        sb_json_w_uint(&w, "msg", 1234567);
        n = sb_json_w_finish(&w);
        SB_CHECK_EQ_U((unsigned char)small[cap], 0x55);
        if (cap >= 26) { /* 25 characters and the NUL */
            SB_CHECK_EQ_U(n, 25);
            SB_CHECK_STR(small, "{\"t\":\"ack\",\"msg\":1234567}");
        } else {
            SB_CHECK_EQ_U(n, 0);
            if (cap > 0) {
                SB_CHECK_EQ_U((unsigned char)small[0], 0);
            }
        }
    }
    sb_json_w_begin(&w, NULL, 10);
    sb_json_w_string(&w, "t", "x");
    SB_CHECK_EQ_U(sb_json_w_finish(&w), 0);
}

/*
 * Random and mutated documents: the parser must never read outside the
 * buffer (the sanitizers watch) and, when it accepts a document, the getters
 * must work on every member name we know. The buffer is exactly as long as
 * the document, so one byte too far is caught.
 */
SB_TEST(random_documents_never_overrun)
{
    static const char *const seeds[] = {
        "{\"t\":\"sale.paid\",\"msg\":7,\"sale\":\"s_01JG0000000000000000000000\",\"ref\":\"00112233aabbccdd\",\"amount\":12550,\"late\":false,\"age\":1}",
        "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Shop \\u20b9\",\"min\":100,\"max\":10000000,\"ttl\":300,\"lang\":\"en+hi\"},\"sale\":null}",
        "{\"a\":[1,2,{\"b\":[true,false,null,\"x\\n\"]}],\"c\":-1.5e3,\"d\":\"\xe2\x82\xb9\"}",
    };
    static const char alphabet[] = "{}[]\":,\\ \n0123456789-+.eEtrufalsn\"\"{{}}u\xc2\xe2\x82\xff";
    static const char *const keys[] = { "t", "msg", "sale", "ref", "amount", "late", "age",
                                        "cfg", "time", "a", "c", "d", "payee" };
    unsigned long accepted = 0;
    unsigned long iter;

    srand(424242u);
    for (iter = 0; iter < 200000; iter++) {
        const char *seed = seeds[(size_t)rand() % 3u];
        size_t n = strlen(seed);
        uint8_t *doc;
        sb_json_val_t root;
        int kind = rand() % 4;
        size_t i;

        if (kind == 0) { /* pure noise from a JSON-ish alphabet */
            n = (size_t)(rand() % 80) + 1u;
        }
        doc = (uint8_t *)malloc(n);
        SB_REQUIRE(doc != NULL);
        if (kind == 0) {
            for (i = 0; i < n; i++) {
                doc[i] = (uint8_t)alphabet[(size_t)rand() % (sizeof alphabet - 1)];
            }
            if (rand() % 2 == 0) {
                doc[0] = '{';
            }
        } else {
            int flips = rand() % 4 + 1;
            memcpy(doc, seed, n);
            while (flips-- > 0) {
                size_t pos = (size_t)rand() % n;
                if (kind == 1) {
                    doc[pos] = (uint8_t)rand();
                } else if (kind == 2) {
                    doc[pos] = (uint8_t)alphabet[(size_t)rand() % (sizeof alphabet - 1)];
                } else {
                    n = pos + 1u; /* truncate (the buffer stays as allocated) */
                }
            }
        }
        if (sb_json_parse_object(doc, n, &root)) {
            size_t k;

            accepted++;
            for (k = 0; k < sizeof keys / sizeof keys[0]; k++) {
                sb_json_val_t v;
                char buf[40];
                uint64_t u;
                bool b;

                if (sb_json_object_get(root, keys[k], &v)) {
                    (void)sb_json_type(v);
                    (void)sb_json_get_string(v, buf, sizeof buf, NULL, NULL);
                    (void)sb_json_get_uint(v, UINT64_MAX, &u);
                    (void)sb_json_get_bool(v, &b);
                    (void)sb_json_object_get(v, "payee", &v);
                }
            }
        }
        free(doc);
    }
    /* The mutations are small, so a fair share must still be valid. */
    SB_CHECK(accepted > 1000);
    SB_CHECK(accepted < 190000);
}

/* The getters stay inside the value even when it was never validated. */
SB_TEST(getters_are_bounded_on_unchecked_input)
{
    static const char *const junk[] = {
        "{", "{\"", "{\"a", "{\"a\"", "{\"a\":", "{\"a\":\"", "{\"a\":\"\\", "{\"a\":\"\\u12",
        "{\"a\":[", "{\"a\":[[[[", "{\"a\":1,", "{\"a\":tru", "{\"a\" \"b\"", "{{{{", "{\"a\":\"\xe2",
    };
    size_t i;

    for (i = 0; i < sizeof junk / sizeof junk[0]; i++) {
        size_t n = strlen(junk[i]);
        uint8_t *copy = (uint8_t *)malloc(n);
        sb_json_val_t obj, v;
        char buf[16];

        SB_REQUIRE(copy != NULL);
        memcpy(copy, junk[i], n);
        obj.p = copy;
        obj.len = n;
        SB_CHECK(!sb_json_object_get(obj, "a", &v) || v.len <= n);
        SB_CHECK(!sb_json_object_get(obj, "zz", &v));
        obj.p = copy + (n > 5 ? 5 : 0);
        obj.len = n > 5 ? n - 5 : n;
        (void)sb_json_get_string(obj, buf, sizeof buf, NULL, NULL);
        free(copy);
    }
}

int main(void)
{
    sb_test_begin("json (strict reader and writer)");
    SB_RUN(accepts_valid_objects);
    SB_RUN(rejects_invalid_documents);
    SB_RUN(rejects_bad_utf8);
    SB_RUN(every_raw_control_character_is_rejected);
    SB_RUN(nesting_limit);
    SB_RUN(hostile_deep_nesting);
    SB_RUN(every_truncation_is_rejected);
    SB_RUN(object_get_finds_members);
    SB_RUN(get_uint_is_strict);
    SB_RUN(get_bool_is_strict);
    SB_RUN(get_string_unescapes_and_counts);
    SB_RUN(get_string_respects_capacity);
    SB_RUN(writer_builds_protocol_messages);
    SB_RUN(writer_escapes_and_reader_reads_it_back);
    SB_RUN(writer_fails_cleanly);
    SB_RUN(random_documents_never_overrun);
    SB_RUN(getters_are_bounded_on_unchecked_input);
    return sb_test_end();
}
