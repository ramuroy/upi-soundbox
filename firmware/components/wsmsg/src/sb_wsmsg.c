/* sb_wsmsg.c - see sb_wsmsg.h. */
#include "sb_wsmsg.h"

#include <string.h>

void sb_wsmsg_reset(sb_wsmsg_t *w)
{
    if (w == NULL) {
        return;
    }
    w->len = 0;
    w->too_long = false;
    w->open = false;
    w->op = 0;
    w->frame_got = 0;
    w->in_frame = false;
}

static sb_wsmsg_result_t broken(sb_wsmsg_t *w)
{
    sb_wsmsg_reset(w);
    return SB_WSMSG_ERROR;
}

sb_wsmsg_result_t sb_wsmsg_feed(sb_wsmsg_t *w, uint8_t op, bool fin, size_t frame_len,
                                size_t offset, const uint8_t *data, size_t len)
{
    size_t room;
    size_t take;

    if (w == NULL || (data == NULL && len > 0u)) {
        return SB_WSMSG_ERROR;
    }
    if (offset == 0u) {
        /* The start of a frame. */
        if (w->in_frame) {
            return broken(w);
        }
        if (op == (uint8_t)SB_WSMSG_TEXT || op == (uint8_t)SB_WSMSG_BINARY) {
            if (w->open) {
                return broken(w); /* a new message inside an unfinished one */
            }
            w->open = true;
            w->op = op;
            w->len = 0;
            w->too_long = false;
        } else if (op != (uint8_t)SB_WSMSG_CONT || !w->open) {
            return broken(w);
        }
        w->in_frame = true;
        w->frame_got = 0;
    }
    if (!w->in_frame || offset != w->frame_got || frame_len < offset ||
        len > frame_len - offset || (len == 0u && offset < frame_len)) {
        return broken(w);
    }
    room = sizeof w->buf - w->len;
    take = len < room ? len : room;
    if (take > 0u) {
        memcpy(w->buf + w->len, data, take);
        w->len += take;
    }
    if (take < len) {
        w->too_long = true;
    }
    w->frame_got += len;
    if (w->frame_got < frame_len) {
        return SB_WSMSG_MORE;
    }
    w->in_frame = false;
    if (!fin) {
        return SB_WSMSG_MORE;
    }
    w->open = false;
    return SB_WSMSG_DONE;
}
