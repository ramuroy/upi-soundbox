/*
 * test_crypto.c - proves the test-only SHA-256 and HMAC-SHA256 are right.
 *
 * Every other test that checks a tag, a proof or a pack hash relies on
 * support/test_sha256.c, so it is checked first against published vectors:
 *   - SHA-256: the examples of FIPS 180-4 / NIST CSRC ("abc", the empty
 *     message, the 448-bit and 896-bit messages, one million "a").
 *   - HMAC-SHA256: all seven cases of RFC 4231, section 4.
 */
#include "sb_test.h"
#include "test_sha256.h"

static void check_sha(const void *msg, size_t len, const char *want_hex)
{
    uint8_t got[32];
    char hex[65];

    test_sha256(msg, len, got);
    test_hex(got, 32, hex);
    SB_CHECK_STR(hex, want_hex);
}

SB_TEST(sha256_nist_examples)
{
    static const char m448[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static const char m896[] =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopq"
        "klmnopqrlmnopqrsmnopqrstnopqrstu";

    check_sha("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check_sha("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check_sha(m448, sizeof m448 - 1,
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    check_sha(m896, sizeof m896 - 1,
              "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
}

SB_TEST(sha256_million_a_streamed)
{
    test_sha256_t s;
    uint8_t chunk[1000];
    uint8_t got[32];
    char hex[65];
    int i;

    memset(chunk, 'a', sizeof chunk);
    test_sha256_init(&s);
    for (i = 0; i < 1000; i++) {
        test_sha256_update(&s, chunk, sizeof chunk);
    }
    test_sha256_final(&s, got);
    test_hex(got, 32, hex);
    SB_CHECK_STR(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

/* Feeding the data in pieces of every size must give the one-shot result. */
SB_TEST(sha256_chunking_is_irrelevant)
{
    uint8_t data[300];
    uint8_t want[32];
    size_t step;
    size_t i;

    for (i = 0; i < sizeof data; i++) {
        data[i] = (uint8_t)(i * 7u + 3u);
    }
    test_sha256(data, sizeof data, want);
    for (step = 1; step <= 130; step++) {
        test_sha256_t s;
        uint8_t got[32];
        size_t off = 0;

        test_sha256_init(&s);
        while (off < sizeof data) {
            size_t n = sizeof data - off < step ? sizeof data - off : step;
            test_sha256_update(&s, data + off, n);
            off += n;
        }
        test_sha256_final(&s, got);
        SB_CHECK_MEM(got, want, 32);
    }
}

static void check_hmac(const uint8_t *key, size_t key_len, const void *data, size_t len,
                       const char *want_hex, size_t want_bytes)
{
    uint8_t got[32];
    char hex[65];

    test_hmac(key, key_len, data, len, got);
    test_hex(got, want_bytes, hex);
    SB_CHECK_STR(hex, want_hex);
}

SB_TEST(hmac_rfc4231_all_cases)
{
    uint8_t key[131];
    uint8_t data[152];
    static const char d6[] = "Test Using Larger Than Block-Size Key - Hash Key First";
    static const char d7[] =
        "This is a test using a larger than block-size key and a larger than block-size data. "
        "The key needs to be hashed before being used by the HMAC algorithm.";
    int n;

    /* Case 1 */
    memset(key, 0x0b, 20);
    check_hmac(key, 20, "Hi There", 8,
               "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", 32);
    /* Case 2: a key shorter than the hash */
    check_hmac((const uint8_t *)"Jefe", 4, "what do ya want for nothing?", 28,
               "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", 32);
    /* Case 3 */
    memset(key, 0xaa, 20);
    memset(data, 0xdd, 50);
    check_hmac(key, 20, data, 50,
               "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe", 32);
    /* Case 4 */
    n = test_unhex("0102030405060708090a0b0c0d0e0f10111213141516171819", key, sizeof key);
    SB_CHECK_EQ_I(n, 25);
    memset(data, 0xcd, 50);
    check_hmac(key, 25, data, 50,
               "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b", 32);
    /* Case 5: output truncated to 128 bits */
    memset(key, 0x0c, 20);
    check_hmac(key, 20, "Test With Truncation", 20, "a3b6167473100ee06e0c796c2955552b", 16);
    /* Case 6: a key longer than the block */
    memset(key, 0xaa, 131);
    check_hmac(key, 131, d6, sizeof d6 - 1,
               "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", 32);
    /* Case 7: key and data longer than the block */
    SB_CHECK_EQ_U(sizeof d7 - 1, 152);
    check_hmac(key, 131, d7, sizeof d7 - 1,
               "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2", 32);
}

SB_TEST(hmac_streamed_equals_one_shot)
{
    static const uint8_t key[32] = { 1, 2, 3, 4, 5 };
    uint8_t data[200];
    uint8_t want[32];
    uint8_t got[32];
    test_hmac_t h;
    size_t i;

    for (i = 0; i < sizeof data; i++) {
        data[i] = (uint8_t)i;
    }
    test_hmac(key, sizeof key, data, sizeof data, want);
    test_hmac_init(&h, key, sizeof key);
    test_hmac_update(&h, data, 9);
    test_hmac_update(&h, data + 9, sizeof data - 9);
    test_hmac_final(&h, got);
    SB_CHECK_MEM(got, want, 32);
}

SB_TEST(hex_helpers)
{
    uint8_t b[4];
    char s[9];

    SB_CHECK_EQ_I(test_unhex("00ff10Ab", b, sizeof b), 4);
    SB_CHECK_EQ_U(b[0], 0x00);
    SB_CHECK_EQ_U(b[1], 0xff);
    SB_CHECK_EQ_U(b[3], 0xab);
    test_hex(b, 4, s);
    SB_CHECK_STR(s, "00ff10ab");
    SB_CHECK_EQ_I(test_unhex("0", b, sizeof b), -1);
    SB_CHECK_EQ_I(test_unhex("zz", b, sizeof b), -1);
    SB_CHECK_EQ_I(test_unhex("0011223344", b, sizeof b), -1);
}

int main(void)
{
    sb_test_begin("crypto (test-only SHA-256 and HMAC)");
    SB_RUN(sha256_nist_examples);
    SB_RUN(sha256_million_a_streamed);
    SB_RUN(sha256_chunking_is_irrelevant);
    SB_RUN(hmac_rfc4231_all_cases);
    SB_RUN(hmac_streamed_equals_one_shot);
    SB_RUN(hex_helpers);
    return sb_test_end();
}
