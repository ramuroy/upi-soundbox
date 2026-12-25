/*
 * test_sha256.h - SHA-256 and HMAC-SHA256 FOR HOST TESTS ONLY.
 *
 * NOT FOR THE DEVICE. It is plain, not hardened against side channels, and
 * it holds keys in ordinary memory. On the ESP32-S3 the device key never
 * leaves the eFuse HMAC peripheral and the session HMAC and the voice-pack
 * hash come from mbedTLS. This file exists so the hardware-free components
 * can be tested on a PC without any library.
 *
 * Written for this project from FIPS 180-4 and RFC 2104. Checked in
 * test_sha256.c against the NIST SHA-256 examples and every RFC 4231 case.
 */
#ifndef TEST_SHA256_H
#define TEST_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define TEST_SHA256_LEN 32u
#define TEST_SHA256_BLOCK 64u

typedef struct {
    uint32_t h[8];
    uint64_t total; /* bytes hashed so far */
    uint8_t buf[TEST_SHA256_BLOCK];
    size_t buf_len;
} test_sha256_t;

void test_sha256_init(test_sha256_t *s);
void test_sha256_update(test_sha256_t *s, const void *data, size_t len);
void test_sha256_final(test_sha256_t *s, uint8_t out[TEST_SHA256_LEN]);
void test_sha256(const void *data, size_t len, uint8_t out[TEST_SHA256_LEN]);

typedef struct {
    test_sha256_t inner;
    test_sha256_t outer;
} test_hmac_t;

void test_hmac_init(test_hmac_t *h, const void *key, size_t key_len);
void test_hmac_update(test_hmac_t *h, const void *data, size_t len);
void test_hmac_final(test_hmac_t *h, uint8_t out[TEST_SHA256_LEN]);
void test_hmac(const void *key, size_t key_len, const void *data, size_t len,
               uint8_t out[TEST_SHA256_LEN]);

/* Hex helpers for tests. test_unhex returns the number of bytes, or -1. */
int test_unhex(const char *hex, uint8_t *out, size_t cap);
void test_hex(const uint8_t *in, size_t len, char *out /* 2*len + 1 */);

#endif /* TEST_SHA256_H */
