/* test_setup.c - Wi-Fi set-up: the steps, the QR text, the form, the page. */
#include "sb_setup.h"
#include "sb_test.h"

static sb_setup_t s;
static sb_setup_form_t form;
static char page[16384];
static size_t page_len;

static bool emit(void *ctx, const char *text, size_t len)
{
    size_t *limit = (size_t *)ctx;

    if (limit != NULL) {
        if (*limit == 0u) {
            return false;
        }
        (*limit)--;
    }
    if (page_len + len >= sizeof page) {
        return false;
    }
    memcpy(page + page_len, text, len);
    page_len += len;
    page[page_len] = '\0';
    return true;
}

static void open_it(bool from_menu)
{
    uint8_t rnd[SB_SETUP_RANDOM_BYTES];
    size_t i;

    for (i = 0; i < sizeof rnd; i++) {
        rnd[i] = (uint8_t)(i * 41u + 3u);
    }
    sb_setup_open(&s, "00112233aabbcdef", rnd, from_menu, 1000);
}

/* "s=<ssid>&p=<pass>&k=<the right token>" */
static bool parse(const char *ssid, const char *pass)
{
    char body[600];
    int n = snprintf(body, sizeof body, "s=%s&p=%s&k=%s", ssid, pass, s.token);

    return sb_setup_parse_form(&s, body, (size_t)n, &form);
}

SB_TEST(opens_with_fresh_secrets)
{
    uint8_t a[SB_SETUP_RANDOM_BYTES] = { 0 };
    char qr[SB_SETUP_QR_SIZE];
    char want[SB_SETUP_QR_SIZE];

    SB_CHECK(!sb_setup_is_open(&s));
    open_it(false);
    SB_CHECK(sb_setup_is_open(&s));
    SB_CHECK_STR(s.ap_ssid, "soundbox-cdef");
    SB_CHECK_EQ_U(strlen(s.ap_pass), 12);
    SB_CHECK_EQ_U(strlen(s.token), 16);
    SB_CHECK(sb_setup_wifi_qr(&s, qr, sizeof qr));
    (void)snprintf(want, sizeof want, "WIFI:T:WPA;S:soundbox-cdef;P:%s;;", s.ap_pass);
    SB_CHECK_STR(qr, want);
    memcpy(want, s.ap_pass, sizeof s.ap_pass);
    sb_setup_open(&s, "x", a, false, 0);
    SB_CHECK(strcmp(want, s.ap_pass) != 0);
    SB_CHECK_STR(s.ap_ssid, "soundbox-x");
}

SB_TEST(qr_text_is_escaped_and_bounded)
{
    char qr[SB_SETUP_QR_SIZE];
    size_t cap;

    open_it(false);
    memcpy(s.ap_ssid, "a;b,c:d\"e\\f", 12);
    memcpy(s.ap_pass, "\\\\\\\\\\\\\\\\\\\\\\\\", 13);
    SB_CHECK(sb_setup_wifi_qr(&s, qr, sizeof qr));
    SB_CHECK_STR(qr, "WIFI:T:WPA;S:a\\;b\\,c\\:d\\\"e\\\\f;P:"
                     "\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\;;");
    for (cap = 1; cap <= strlen(qr); cap++) {
        char small[SB_SETUP_QR_SIZE];

        SB_CHECK(!sb_setup_wifi_qr(&s, small, cap));
        SB_CHECK_STR(small, "");
    }
    SB_CHECK(!sb_setup_wifi_qr(&s, qr, 0));
    sb_setup_close(&s);
    SB_CHECK(!sb_setup_wifi_qr(&s, qr, sizeof qr));
}

SB_TEST(good_forms)
{
    char hex[65];

    open_it(false);
    SB_CHECK(parse("My+Shop", "p%40ss+w%25rd%26"));
    SB_CHECK_STR(form.ssid, "My Shop");
    SB_CHECK_STR(form.pass, "p@ss w%rd&");
    SB_CHECK(parse("caf%C3%A9", ""));
    SB_CHECK_STR(form.ssid, "caf\xC3\xA9");
    SB_CHECK_STR(form.pass, "");
    SB_CHECK(parse("12345678901234567890123456789012", "12345678"));
    SB_CHECK(parse("x", "123456789012345678901234567890123456789012345678901234567890123"));
    memset(hex, 'a', 64);
    hex[64] = '\0';
    SB_CHECK(parse("x", hex));
}

SB_TEST(refused_forms)
{
    char hex[66];
    char body[SB_SETUP_FORM_MAX + 8u];

    open_it(false);
    SB_CHECK(parse("shop", "12345678"));
    SB_CHECK(!parse("", "12345678"));
    SB_CHECK_STR(form.pass, ""); /* nothing is left behind */
    SB_CHECK(!parse("123456789012345678901234567890123", "12345678"));
    SB_CHECK(!parse("shop", "1234567"));
    SB_CHECK(!parse("shop", "1234567%C3%A9"));
    memset(hex, 'g', 64);
    hex[64] = '\0';
    SB_CHECK(!parse("shop", hex)); /* 64 characters must be hex */
    memset(hex, 'a', 65);
    hex[65] = '\0';
    SB_CHECK(!parse("shop", hex));
    SB_CHECK(!parse("shop%00", "12345678"));
    SB_CHECK(!parse("shop%0A", "12345678"));
    SB_CHECK(!parse("shop%7F", "12345678"));
    SB_CHECK(!parse("shop%", "12345678"));
    SB_CHECK(!parse("shop%4", "12345678"));
    SB_CHECK(!parse("shop%zz", "12345678"));
    SB_CHECK(!parse("shop&s=two", "12345678"));
    SB_CHECK(!parse("shop&x=1", "12345678"));
    SB_CHECK(!parse("shop&", "12345678"));

    /* The token: absent, wrong, cut short, too long. */
    SB_CHECK(!sb_setup_parse_form(&s, "s=shop&p=12345678", 17, &form));
    (void)snprintf(body, sizeof body, "s=shop&p=12345678&k=%.15s", s.token);
    SB_CHECK(!sb_setup_parse_form(&s, body, strlen(body), &form));
    (void)snprintf(body, sizeof body, "s=shop&p=12345678&k=%sx", s.token);
    SB_CHECK(!sb_setup_parse_form(&s, body, strlen(body), &form));
    (void)snprintf(body, sizeof body, "s=shop&p=12345678&k=%s", s.token);
    SB_CHECK(sb_setup_parse_form(&s, body, strlen(body), &form));
    body[strlen(body) - 1u] ^= 1;
    SB_CHECK(!sb_setup_parse_form(&s, body, strlen(body), &form));

    /* Fields may come in any order; an over-long body is not read. */
    (void)snprintf(body, sizeof body, "k=%s&p=12345678&s=shop", s.token);
    SB_CHECK(sb_setup_parse_form(&s, body, strlen(body), &form));
    memset(body, 'a', sizeof body);
    SB_CHECK(!sb_setup_parse_form(&s, body, SB_SETUP_FORM_MAX + 1u, &form));
    SB_CHECK(!sb_setup_parse_form(&s, NULL, 0, &form));
    SB_CHECK(!sb_setup_parse_form(&s, "", 0, NULL));
    sb_setup_close(&s);
    SB_CHECK(!parse("shop", "12345678"));
}

SB_TEST(steps_first_time)
{
    open_it(false);
    SB_CHECK_EQ_I(s.step, SB_SETUP_JOIN_AP);
    /* No Wi-Fi stored: it waits for ever. */
    SB_CHECK_EQ_I(sb_setup_tick(&s, 1000000000), SB_SETUP_DO_NOTHING);
    sb_setup_on_phone(&s, true, 2000);
    SB_CHECK_EQ_I(s.step, SB_SETUP_OPEN_PAGE);
    sb_setup_on_phone(&s, false, 2500);
    SB_CHECK_EQ_I(s.step, SB_SETUP_JOIN_AP);
    sb_setup_on_phone(&s, true, 2600);
    SB_CHECK(sb_setup_on_form(&s, 3000));
    SB_CHECK_EQ_I(s.step, SB_SETUP_TRYING);
    SB_CHECK(!sb_setup_on_form(&s, 3001)); /* one at a time */
    SB_CHECK_EQ_I(sb_setup_on_join_failed(&s, SB_SETUP_WHY_PASSWORD, 4000), SB_SETUP_DO_STOP);
    SB_CHECK_EQ_I(s.step, SB_SETUP_FAILED);
    SB_CHECK_EQ_I(s.why, SB_SETUP_WHY_PASSWORD);
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 4100), SB_SETUP_DO_NOTHING);
    /* The phone may send the form again. */
    SB_CHECK(sb_setup_on_form(&s, 5000));
    SB_CHECK_EQ_I(sb_setup_tick(&s, 5000 + SB_SETUP_JOIN_MS - 1u), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(sb_setup_tick(&s, 5000 + SB_SETUP_JOIN_MS), SB_SETUP_DO_STOP);
    SB_CHECK_EQ_I(s.why, SB_SETUP_WHY_NO_ADDRESS);
    SB_CHECK(sb_setup_on_form(&s, 50000));
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 51000), SB_SETUP_DO_STORE);
    SB_CHECK_EQ_I(s.step, SB_SETUP_CHECKING);
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 51001), SB_SETUP_DO_NOTHING);
    /* The backend is slow: say so, keep the access point, finish later. */
    SB_CHECK_EQ_I(sb_setup_tick(&s, 51000 + SB_SETUP_CHECK_MS), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(s.step, SB_SETUP_FAILED);
    SB_CHECK_EQ_I(s.why, SB_SETUP_WHY_SERVER);
    SB_CHECK(sb_setup_is_open(&s));
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 200000), SB_SETUP_DO_CLOSE);
    SB_CHECK_EQ_I(s.step, SB_SETUP_DONE);
    SB_CHECK(!sb_setup_is_open(&s));
    SB_CHECK_STR(s.ap_pass, ""); /* wiped */
}

/* Finding 11: a network that worked once is tried for ever. */
SB_TEST(a_stored_network_is_never_given_up)
{
    open_it(false);
    SB_CHECK(sb_setup_on_form(&s, 3000));
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 4000), SB_SETUP_DO_STORE);
    SB_CHECK(s.stored);
    /* The router restarts while the backend is being asked. */
    SB_CHECK_EQ_I(sb_setup_on_join_failed(&s, SB_SETUP_WHY_NOT_FOUND, 5000),
                  SB_SETUP_DO_NOTHING); /* not DO_STOP: the radio goes on trying */
    SB_CHECK_EQ_I(s.step, SB_SETUP_FAILED);
    SB_CHECK_EQ_I(sb_setup_on_join_failed(&s, SB_SETUP_WHY_NOT_FOUND, 6000),
                  SB_SETUP_DO_NOTHING);
    /* It is back an hour later: on it goes without anybody touching it. */
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 3600000), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(s.step, SB_SETUP_CHECKING);
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 3601000), SB_SETUP_DO_CLOSE);
    SB_CHECK(!sb_setup_is_open(&s));

    /* Another network is tried and fails: DO_STOP, and stored tells the caller
     * to join the good one again. */
    open_it(false);
    SB_CHECK(!s.stored);
    SB_CHECK(sb_setup_on_form(&s, 3000));
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 4000), SB_SETUP_DO_STORE);
    (void)sb_setup_tick(&s, 4000 + SB_SETUP_CHECK_MS);
    SB_CHECK_EQ_I(s.step, SB_SETUP_FAILED);
    SB_CHECK(sb_setup_on_form(&s, 70000));
    /* An answer through the network before is no proof for this one. */
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 70001), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(sb_setup_on_join_failed(&s, SB_SETUP_WHY_PASSWORD, 71000), SB_SETUP_DO_STOP);
    SB_CHECK(s.stored);
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 72000), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 73000), SB_SETUP_DO_CLOSE);
}

SB_TEST(steps_from_menu)
{
    open_it(true);
    SB_CHECK_EQ_I(sb_setup_tick(&s, 1000 + SB_SETUP_IDLE_MS - 1u), SB_SETUP_DO_NOTHING);
    SB_CHECK_EQ_I(sb_setup_tick(&s, 1000 + SB_SETUP_IDLE_MS), SB_SETUP_DO_CLOSE);
    SB_CHECK_EQ_I(s.step, SB_SETUP_OFF);
    SB_CHECK_STR(s.ap_pass, "");
    open_it(true);
    sb_setup_on_phone(&s, true, 500000); /* the time starts again */
    SB_CHECK_EQ_I(sb_setup_tick(&s, 500000 + SB_SETUP_IDLE_MS - 1u), SB_SETUP_DO_NOTHING);
    SB_CHECK(sb_setup_on_form(&s, 600000));
    SB_CHECK_EQ_I(sb_setup_on_address(&s, 601000), SB_SETUP_DO_STORE);
    SB_CHECK_EQ_I(sb_setup_on_server(&s, 602000), SB_SETUP_DO_CLOSE);
    SB_CHECK_EQ_I(sb_setup_tick(&s, UINT64_MAX), SB_SETUP_DO_NOTHING);
    /* Late events after the end change nothing. */
    SB_CHECK_EQ_I(sb_setup_on_join_failed(&s, SB_SETUP_WHY_PASSWORD, 1), SB_SETUP_DO_NOTHING);
    SB_CHECK(!sb_setup_on_form(&s, 1));
}

SB_TEST(page_escapes_names_from_the_air)
{
    static const sb_setup_net_t nets[] = {
        { "Shop & Sons", -40, false },
        { "<script>alert(1)</script>", -80, true },
        { "\"onclick='x", -60, false },
        { "", -30, false },
        { "bell\x07", -30, false },
    };
    size_t limit;

    open_it(false);
    page_len = 0;
    SB_CHECK(sb_setup_page(&s, nets, 5, emit, NULL));
    SB_CHECK(strstr(page, "Shop &amp; Sons") != NULL);
    SB_CHECK(strstr(page, "&lt;script&gt;alert(1)&lt;/script&gt; (open) - weak") != NULL);
    SB_CHECK(strstr(page, "<script") == NULL);
    SB_CHECK(strstr(page, "data-n=\"&quot;onclick=&#39;x\"") != NULL);
    SB_CHECK(strstr(page, "bell?") != NULL);
    SB_CHECK(strstr(page, s.token) != NULL);
    SB_CHECK(strstr(page, s.ap_pass) == NULL);
    SB_CHECK(strstr(page, "class=\"w\"") == NULL);

    SB_CHECK(sb_setup_on_form(&s, 5));
    (void)sb_setup_on_join_failed(&s, SB_SETUP_WHY_PASSWORD, 6);
    page_len = 0;
    SB_CHECK(sb_setup_page(&s, NULL, 0, emit, NULL));
    SB_CHECK(strstr(page, "Wrong Wi-Fi password") != NULL);

    /* A connection that breaks stops the page. */
    for (limit = 0; limit < 10u; limit++) {
        size_t left = limit;

        page_len = 0;
        SB_CHECK(!sb_setup_page(&s, nets, 5, emit, &left));
    }
    page_len = 0;
    SB_CHECK(sb_setup_page_result(true, emit, NULL));
    SB_CHECK(strstr(page, "Connecting") != NULL);
    page_len = 0;
    SB_CHECK(sb_setup_page_result(false, emit, NULL));
    SB_CHECK(strstr(page, "Not accepted") != NULL);
    SB_CHECK(!sb_setup_page(&s, NULL, 3, emit, NULL));
}

int main(void)
{
    sb_test_begin("setup");
    SB_RUN(opens_with_fresh_secrets);
    SB_RUN(qr_text_is_escaped_and_bounded);
    SB_RUN(good_forms);
    SB_RUN(refused_forms);
    SB_RUN(steps_first_time);
    SB_RUN(a_stored_network_is_never_given_up);
    SB_RUN(steps_from_menu);
    SB_RUN(page_escapes_names_from_the_air);
    return sb_test_end();
}
