/* test_update.c - when an update is installed, confirmed, refused. */
#include "sb_test.h"
#include "sb_update.h"

#define SLOT 0x300000u
#define URL "https://example.invalid/fw.bin"
/* 2026-12-25 21:30:00 UTC = 03:00:00 on the 26th in India. */
#define THREE_AM UINT64_C(1798234200)

static sb_update_t u;
static const uint8_t sha[32] = { 1, 2, 3 };
static const uint8_t sha2[32] = { 9 };

static void fresh(void)
{
    SB_CHECK(!sb_update_init(&u, "1.0.0", "", "", false, SLOT, 0));
}

SB_TEST(offers)
{
    fresh();
    SB_CHECK(!sb_update_on_offer(&u, "1.0.0", URL, sha, 1000)); /* running it */
    SB_CHECK(!sb_update_on_offer(&u, "", URL, sha, 1000));
    SB_CHECK(!sb_update_on_offer(&u, "123456789012345678901234567890123", URL, sha, 1000));
    SB_CHECK(!sb_update_on_offer(&u, "1.1\n", URL, sha, 1000));
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", "http://example.invalid/fw.bin", sha, 1000));
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", URL, sha, 0));
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", URL, sha, SLOT + 1u));
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", URL, NULL, 5));
    SB_CHECK(!u.have_offer);
    SB_CHECK(sb_update_on_offer(&u, "1.1.0", URL, sha, SLOT));
    SB_CHECK(u.have_offer);
    SB_CHECK_STR(u.offer.url, URL);
}

SB_TEST(waits_for_yes_or_the_quiet_hour)
{
    const sb_ms_t t = 100000000;
    const sb_ms_t long_idle = t - SB_UPDATE_IDLE_MS;

    fresh();
    SB_CHECK(!sb_update_start_now(&u, true, 0, THREE_AM, t)); /* nothing offered */
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    SB_CHECK(!sb_update_start_now(&u, true, 0, THREE_AM - 1u, t));
    SB_CHECK(!sb_update_start_now(&u, true, 0, THREE_AM + 3600u, t));
    SB_CHECK(!sb_update_start_now(&u, true, 0, 0, t)); /* clock not set */
    SB_CHECK(!sb_update_start_now(&u, false, 0, THREE_AM, t));
    SB_CHECK(!sb_update_start_now(&u, true, long_idle + 1u, THREE_AM, t));
    SB_CHECK(sb_update_start_now(&u, true, long_idle, THREE_AM, t));
    SB_CHECK(!sb_update_start_now(&u, true, long_idle, THREE_AM, t)); /* one at a time */
    fresh();
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    SB_CHECK(sb_update_start_now(&u, true, 0, THREE_AM + 3599u, t));

    fresh();
    sb_update_confirm(&u); /* nothing to confirm */
    SB_CHECK(!u.confirmed);
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    sb_update_confirm(&u);
    SB_CHECK(!sb_update_start_now(&u, false, t, 0, t)); /* not during a sale */
    /* The same offer again keeps the yes; another image does not. */
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    SB_CHECK(u.confirmed);
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha2, 1000);
    SB_CHECK(!u.confirmed);
    sb_update_confirm(&u);
    SB_CHECK(sb_update_start_now(&u, true, t, 0, t));
    SB_CHECK(!sb_update_on_offer(&u, "1.2.0", URL, sha, 1000)); /* busy */
    SB_CHECK_STR(u.offer.version, "1.1.0");
}

SB_TEST(failed_downloads)
{
    sb_ms_t t = 5000;
    unsigned i;

    fresh();
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    sb_update_confirm(&u);
    for (i = 0; i < SB_UPDATE_TRIES; i++) {
        SB_CHECK(!u.have_result);
        SB_CHECK(sb_update_start_now(&u, true, 0, 0, t));
        sb_update_on_failed(&u, "hash mismatch", t);
        SB_CHECK(!sb_update_start_now(&u, true, 0, 0, t + SB_UPDATE_RETRY_MS - 1u));
        t += SB_UPDATE_RETRY_MS;
    }
    SB_CHECK(u.have_result && !u.result_ok);
    SB_CHECK_STR(u.result_version, "1.1.0");
    SB_CHECK_STR(u.result_detail, "hash mismatch");
    SB_CHECK(!sb_update_start_now(&u, true, 0, THREE_AM, t));
    SB_CHECK(!sb_update_result_sent(&u)); /* nothing stored changed */
    /* A new yes starts over, at once. */
    sb_update_confirm(&u);
    SB_CHECK(sb_update_start_now(&u, true, 0, 0, t));
}

SB_TEST(good_update_across_the_restart)
{
    fresh();
    (void)sb_update_on_offer(&u, "1.1.0", URL, sha, 1000);
    sb_update_confirm(&u);
    SB_CHECK(sb_update_start_now(&u, true, 0, 0, 10));
    sb_update_on_installed(&u);
    SB_CHECK_STR(u.trying, "1.1.0");

    SB_CHECK(!sb_update_init(&u, "1.1.0", "1.1.0", "", true, SLOT, 50));
    SB_CHECK(!u.have_result);
    SB_CHECK(!sb_update_trial_over(&u, 50 + SB_UPDATE_TRIAL_MS - 1u));
    SB_CHECK(sb_update_trial_over(&u, 50 + SB_UPDATE_TRIAL_MS));
    /* Nothing is installed during the trial. */
    (void)sb_update_on_offer(&u, "1.2.0", URL, sha, 1000);
    sb_update_confirm(&u);
    SB_CHECK(!sb_update_start_now(&u, true, 0, 0, 60));
    SB_CHECK(sb_update_on_ready(&u));
    SB_CHECK(!sb_update_on_ready(&u)); /* once */
    SB_CHECK(!sb_update_trial_over(&u, UINT64_MAX));
    SB_CHECK(u.have_result && u.result_ok);
    SB_CHECK_STR(u.result_version, "1.1.0");
    SB_CHECK(sb_update_result_sent(&u));
    SB_CHECK_STR(u.trying, "");
    SB_CHECK(!sb_update_result_sent(&u));

    /* Confirmed, but the power went before the result was sent. */
    SB_CHECK(!sb_update_init(&u, "1.1.0", "1.1.0", "", false, SLOT, 0));
    SB_CHECK(u.have_result && u.result_ok);
}

SB_TEST(rolled_back)
{
    SB_CHECK(sb_update_init(&u, "1.0.0", "1.1.0", "", false, SLOT, 0));
    SB_CHECK(u.have_result && !u.result_ok);
    SB_CHECK_STR(u.result_version, "1.1.0");
    SB_CHECK_STR(u.result_detail, "rolled back");
    SB_CHECK_STR(u.refused, "1.1.0");
    /* The same version is not tried again, another one is. */
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", URL, sha, 1000));
    SB_CHECK(sb_update_on_offer(&u, "1.1.1", URL, sha, 1000));
    SB_CHECK(sb_update_result_sent(&u));
    SB_CHECK_STR(u.refused, "1.1.0");
    SB_CHECK(!sb_update_init(&u, "1.0.0", "", "1.1.0", false, SLOT, 0));
    SB_CHECK(!sb_update_on_offer(&u, "1.1.0", URL, sha, 1000));
}

int main(void)
{
    sb_test_begin("update");
    SB_RUN(offers);
    SB_RUN(waits_for_yes_or_the_quiet_hour);
    SB_RUN(failed_downloads);
    SB_RUN(good_update_across_the_restart);
    SB_RUN(rolled_back);
    return sb_test_end();
}
