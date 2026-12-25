/*
 * sb_wsmsg.h - one WebSocket message from the pieces the transport delivers.
 *
 * A message can arrive in two kinds of pieces: a frame read in parts (the
 * same frame, a growing offset), and a message split over several frames
 * (RFC 6455 section 5.4: text or binary first, then continuation frames, the
 * last with FIN). This joins both and keeps to a limit, so a peer cannot make
 * the device collect more than one message of SB_WSMSG_MAX bytes.
 *
 * Control frames (close, ping, pong) are not messages: do not pass them here.
 */
#ifndef SB_WSMSG_H
#define SB_WSMSG_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The longest message protocol.md allows: 32 bytes of tag + 4096. One byte
 * more is collected, so that sb_link sees an oversize frame and closes with
 * the right code. */
#define SB_WSMSG_MAX 4129u

typedef enum {
    SB_WSMSG_CONT = 0x0,
    SB_WSMSG_TEXT = 0x1,
    SB_WSMSG_BINARY = 0x2
} sb_wsmsg_op_t;

typedef enum {
    SB_WSMSG_MORE = 0, /* kept; the message is not complete */
    SB_WSMSG_DONE,     /* buf[0..len) is a whole message of kind op */
    SB_WSMSG_ERROR     /* the pieces break RFC 6455: close the connection */
} sb_wsmsg_result_t;

typedef struct {
    uint8_t buf[SB_WSMSG_MAX];
    size_t len;       /* bytes kept, at most SB_WSMSG_MAX */
    bool too_long;    /* the message was longer; buf holds its beginning */
    bool open;        /* a message has begun */
    uint8_t op;       /* SB_WSMSG_TEXT or SB_WSMSG_BINARY */
    size_t frame_got; /* bytes of the current frame seen so far */
    bool in_frame;
} sb_wsmsg_t;

/* Forget everything (new connection). */
void sb_wsmsg_reset(sb_wsmsg_t *w);

/*
 * One piece. op and fin are those of the frame, frame_len its whole payload
 * length, offset the position of data in it.
 * After SB_WSMSG_DONE the message stays readable until the next call.
 */
sb_wsmsg_result_t sb_wsmsg_feed(sb_wsmsg_t *w, uint8_t op, bool fin, size_t frame_len,
                                size_t offset, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* SB_WSMSG_H */
