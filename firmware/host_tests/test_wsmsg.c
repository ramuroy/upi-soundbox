/* test_wsmsg.c - WebSocket messages put back together from pieces. */
#include "sb_test.h"
#include "sb_wsmsg.h"

#include <stdlib.h>

static sb_wsmsg_t w;
static uint8_t src[SB_WSMSG_MAX + 600u];

static void fill(void)
{
    size_t i;

    for (i = 0; i < sizeof src; i++) {
        src[i] = (uint8_t)(i * 7u + (i >> 8));
    }
}

SB_TEST(one_frame)
{
    sb_wsmsg_reset(&w);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 5, 0, src, 5), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, 5);
    SB_CHECK_EQ_U(w.op, SB_WSMSG_TEXT);
    SB_CHECK_MEM(w.buf, src, 5);
    /* The next message starts afresh. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, true, 3, 0, src + 9, 3), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, 3);
    SB_CHECK_EQ_U(w.op, SB_WSMSG_BINARY);
    SB_CHECK_MEM(w.buf, src + 9, 3);
}

SB_TEST(empty_messages)
{
    sb_wsmsg_reset(&w);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, true, 0, 0, NULL, 0), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, 0);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, false, 0, 0, NULL, 0), SB_WSMSG_MORE);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_CONT, true, 2, 0, src, 2), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, 2);
}

SB_TEST(broken_sequences)
{
    sb_wsmsg_reset(&w);
    /* A continuation with nothing before it. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_CONT, true, 1, 0, src, 1), SB_WSMSG_ERROR);
    /* A new message inside an unfinished one. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, false, 1, 0, src, 1), SB_WSMSG_MORE);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 1, 0, src, 1), SB_WSMSG_ERROR);
    /* After an error it starts clean. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 1, 0, src, 1), SB_WSMSG_DONE);
    /* A gap, a repeat, too much, and nothing where there should be bytes. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 9, 0, src, 4), SB_WSMSG_MORE);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 9, 5, src, 4), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 9, 0, src, 4), SB_WSMSG_MORE);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 9, 0, src, 4), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 4, 0, src, 5), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 4, 0, src, 0), SB_WSMSG_ERROR);
    /* The middle of a frame without its start; other opcodes; NULL. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 9, 4, src, 4), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, 0x9, true, 1, 0, src, 1), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, 0x3, true, 1, 0, src, 1), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_TEXT, true, 1, 0, NULL, 1), SB_WSMSG_ERROR);
    SB_CHECK_EQ_I(sb_wsmsg_feed(NULL, SB_WSMSG_TEXT, true, 1, 0, src, 1), SB_WSMSG_ERROR);
}

SB_TEST(limit)
{
    sb_wsmsg_reset(&w);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, true, SB_WSMSG_MAX, 0, src, SB_WSMSG_MAX),
                  SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, SB_WSMSG_MAX);
    SB_CHECK(!w.too_long);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, true, SB_WSMSG_MAX + 1u, 0, src,
                                SB_WSMSG_MAX + 1u), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, SB_WSMSG_MAX);
    SB_CHECK(w.too_long);
    /* Over the limit by way of many frames. */
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_BINARY, false, 4000, 0, src, 4000), SB_WSMSG_MORE);
    SB_CHECK(!w.too_long);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_CONT, false, 4000, 0, src, 4000), SB_WSMSG_MORE);
    SB_CHECK_EQ_I(sb_wsmsg_feed(&w, SB_WSMSG_CONT, true, 4000, 0, src, 4000), SB_WSMSG_DONE);
    SB_CHECK_EQ_U(w.len, SB_WSMSG_MAX);
    SB_CHECK(w.too_long);
}

/* Any message, cut at random into frames and the frames into pieces, comes
 * back whole. */
SB_TEST(random_cuts)
{
    unsigned round;

    srand(20261225);
    sb_wsmsg_reset(&w);
    for (round = 0; round < 3000u; round++) {
        size_t total = (size_t)rand() % SB_WSMSG_MAX;
        uint8_t op = (rand() & 1) != 0 ? SB_WSMSG_TEXT : SB_WSMSG_BINARY;
        size_t sent = 0;
        bool first = true;
        sb_wsmsg_result_t r = SB_WSMSG_MORE;

        while (r == SB_WSMSG_MORE) {
            size_t frame = (size_t)rand() % (total - sent + 1u);
            size_t at = 0;
            bool fin;

            if ((rand() & 3) == 0) {
                frame = total - sent;
            }
            fin = sent + frame == total;
            do {
                size_t piece = frame == at ? 0u : 1u + (size_t)rand() % (frame - at);

                r = sb_wsmsg_feed(&w, first ? op : (uint8_t)SB_WSMSG_CONT, fin, frame, at,
                                  src + sent + at, piece);
                at += piece;
                SB_REQUIRE(r != SB_WSMSG_ERROR);
            } while (at < frame);
            sent += frame;
            first = false;
        }
        SB_REQUIRE(w.len == total && w.op == op && !w.too_long);
        SB_REQUIRE(memcmp(w.buf, src, total) == 0);
    }
}

int main(void)
{
    sb_test_begin("wsmsg");
    fill();
    SB_RUN(one_frame);
    SB_RUN(empty_messages);
    SB_RUN(broken_sequences);
    SB_RUN(limit);
    SB_RUN(random_cuts);
    return sb_test_end();
}
