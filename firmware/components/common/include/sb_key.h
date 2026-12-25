/*
 * sb_key.h - the 16 logical keys of the soundbox keypad.
 *
 * The keypad component produces these; the amount and sale components
 * consume them. The physical position of each key is in sb_keypad.c only.
 */
#ifndef SB_KEY_H
#define SB_KEY_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SB_KEY_NONE = 0,
    SB_KEY_0,
    SB_KEY_1,
    SB_KEY_2,
    SB_KEY_3,
    SB_KEY_4,
    SB_KEY_5,
    SB_KEY_6,
    SB_KEY_7,
    SB_KEY_8,
    SB_KEY_9,
    SB_KEY_DOT,
    SB_KEY_CLEAR,  /* backspace; auto-repeats while held */
    SB_KEY_ENTER,  /* make the QR */
    SB_KEY_CANCEL, /* cancel the sale */
    SB_KEY_REPEAT, /* say the last announcement again */
    SB_KEY_MENU,
    SB_KEY_COUNT   /* 17: SB_KEY_NONE plus the 16 keys */
} sb_key_t;

/* 0..9 for a digit key, -1 for any other key. */
static inline int sb_key_digit(sb_key_t k)
{
    return (k >= SB_KEY_0 && k <= SB_KEY_9) ? (int)k - (int)SB_KEY_0 : -1;
}

#ifdef __cplusplus
}
#endif

#endif /* SB_KEY_H */
