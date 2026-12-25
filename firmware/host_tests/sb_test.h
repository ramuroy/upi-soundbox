/*
 * sb_test.h - the host test framework. One header, no dependencies.
 *
 * Use:
 *     SB_TEST(adds_up) { SB_CHECK_EQ_U(1 + 1, 2); }
 *     int main(void) {
 *         sb_test_begin("example");
 *         SB_RUN(adds_up);
 *         return sb_test_end();
 *     }
 *
 * A failed check prints file:line and the two values, counts as a failure
 * and lets the test carry on. SB_REQUIRE leaves the test function at once
 * (use it when carrying on would dereference something invalid).
 * A test that is written but never passed to SB_RUN fails the build
 * (-Wunused-function with -Werror).
 *
 * sb_test_end() prints one summary line and returns 0 only when every check
 * passed, so "make" stops on the first failing binary.
 */
#ifndef SB_TEST_H
#define SB_TEST_H

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char *sb_test_suite_ = "?";
static const char *sb_test_current_ = "?";
static unsigned long sb_test_tests_;
static unsigned long sb_test_checks_;
static unsigned long sb_test_failed_;
static unsigned long sb_test_failed_tests_;
static unsigned long sb_test_fail_at_start_;

static inline void sb_test_begin(const char *suite)
{
    sb_test_suite_ = suite;
    sb_test_tests_ = sb_test_checks_ = sb_test_failed_ = sb_test_failed_tests_ = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
}

static inline void sb_test_fail_(const char *file, int line, const char *what)
{
    sb_test_failed_++;
    printf("FAIL %s:%d: [%s] %s\n", file, line, sb_test_current_, what);
}

static inline int sb_test_check_(int ok, const char *file, int line, const char *expr)
{
    sb_test_checks_++;
    if (!ok) {
        sb_test_fail_(file, line, expr);
    }
    return ok;
}

static inline int sb_test_eq_u_(uint64_t a, uint64_t b, const char *file, int line,
                                const char *ea, const char *eb)
{
    sb_test_checks_++;
    if (a != b) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s == %s: got %" PRIu64 " (0x%" PRIx64 "), want %" PRIu64 " (0x%" PRIx64 ")",
                 ea, eb, a, a, b, b);
        sb_test_fail_(file, line, msg);
        return 0;
    }
    return 1;
}

static inline int sb_test_eq_i_(int64_t a, int64_t b, const char *file, int line,
                                const char *ea, const char *eb)
{
    sb_test_checks_++;
    if (a != b) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s == %s: got %" PRId64 ", want %" PRId64, ea, eb, a, b);
        sb_test_fail_(file, line, msg);
        return 0;
    }
    return 1;
}

static inline int sb_test_eq_str_(const char *a, const char *b, const char *file, int line,
                                  const char *ea, const char *eb)
{
    sb_test_checks_++;
    if (a == NULL || b == NULL || strcmp(a, b) != 0) {
        char msg[700];
        snprintf(msg, sizeof msg, "%s == %s: got \"%.300s\", want \"%.300s\"", ea, eb,
                 a ? a : "(null)", b ? b : "(null)");
        sb_test_fail_(file, line, msg);
        return 0;
    }
    return 1;
}

static inline int sb_test_eq_mem_(const void *a, const void *b, size_t n, const char *file,
                                  int line, const char *ea, const char *eb)
{
    sb_test_checks_++;
    if (memcmp(a, b, n) != 0) {
        const unsigned char *pa = (const unsigned char *)a;
        const unsigned char *pb = (const unsigned char *)b;
        size_t i = 0;
        char msg[256];
        while (i < n && pa[i] == pb[i]) {
            i++;
        }
        snprintf(msg, sizeof msg, "%s == %s (%zu bytes): differ at byte %zu: got 0x%02x, want 0x%02x",
                 ea, eb, n, i, (unsigned)pa[i], (unsigned)pb[i]);
        sb_test_fail_(file, line, msg);
        return 0;
    }
    return 1;
}

static inline void sb_test_run_(const char *name, void (*fn)(void))
{
    sb_test_current_ = name;
    sb_test_tests_++;
    sb_test_fail_at_start_ = sb_test_failed_;
    fn();
    if (sb_test_failed_ != sb_test_fail_at_start_) {
        sb_test_failed_tests_++;
    }
}

static inline int sb_test_end(void)
{
    printf("[%s] %lu tests, %lu checks, %lu failed checks in %lu tests: %s\n", sb_test_suite_,
           sb_test_tests_, sb_test_checks_, sb_test_failed_, sb_test_failed_tests_,
           sb_test_failed_ == 0 ? "PASS" : "FAIL");
    return sb_test_failed_ == 0 ? 0 : 1;
}

#define SB_TEST(name) static void name(void)
#define SB_RUN(name) sb_test_run_(#name, name)

#define SB_CHECK(cond) sb_test_check_((cond) ? 1 : 0, __FILE__, __LINE__, #cond)
#define SB_FAIL(text) sb_test_check_(0, __FILE__, __LINE__, text)
#define SB_CHECK_EQ_U(a, b) \
    sb_test_eq_u_((uint64_t)(a), (uint64_t)(b), __FILE__, __LINE__, #a, #b)
#define SB_CHECK_EQ_I(a, b) \
    sb_test_eq_i_((int64_t)(a), (int64_t)(b), __FILE__, __LINE__, #a, #b)
#define SB_CHECK_STR(a, b) sb_test_eq_str_((a), (b), __FILE__, __LINE__, #a, #b)
#define SB_CHECK_MEM(a, b, n) sb_test_eq_mem_((a), (b), (n), __FILE__, __LINE__, #a, #b)

#define SB_REQUIRE(cond)                                               \
    do {                                                               \
        if (!sb_test_check_((cond) ? 1 : 0, __FILE__, __LINE__, #cond)) \
            return;                                                    \
    } while (0)

#endif /* SB_TEST_H */
