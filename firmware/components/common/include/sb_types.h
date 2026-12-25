/*
 * sb_types.h - types shared by every hardware-free component.
 *
 * Portable C11. No ESP-IDF, FreeRTOS or hardware headers.
 */
#ifndef SB_TYPES_H
#define SB_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Money is whole paise in an unsigned 64-bit integer. Never floating point.
 *
 * SB_PAISE_HARD_MAX is the largest amount any component handles:
 * Rs 99,99,99,999.99. Above that the Indian system needs "arab", for which
 * the voice pack has no clip. The limits a shop really uses come from the
 * server at run time (protocol.md 5.2, cfg.min and cfg.max) and are far lower.
 */
typedef uint64_t sb_paise_t;
#define SB_PAISE_HARD_MAX UINT64_C(99999999999)

/* Default limits until the server sends cfg (protocol.md 5.1). */
#define SB_PAISE_DEFAULT_MIN UINT64_C(100)
#define SB_PAISE_DEFAULT_MAX UINT64_C(10000000)

/* Monotonic time in milliseconds since boot. 64 bits: it never wraps. */
typedef uint64_t sb_ms_t;

/* One spoken language. */
typedef enum {
    SB_LANG_EN = 0,
    SB_LANG_HI = 1,
    SB_LANG_COUNT
} sb_lang_t;

/* cfg.lang of protocol.md 5.2: "en", "hi" or "en+hi". */
typedef enum {
    SB_LANG_MODE_EN = 0,
    SB_LANG_MODE_HI = 1,
    SB_LANG_MODE_EN_HI = 2
} sb_lang_mode_t;

#ifdef __cplusplus
}
#endif

#endif /* SB_TYPES_H */
