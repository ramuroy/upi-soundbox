/*
 * messages.h - one good message of every kind in protocol.md section 5, and
 * hand-made odd ones. Seeds for the fuzzer and templates that the link
 * targets mutate.
 */
#ifndef FUZZ_MESSAGES_H
#define FUZZ_MESSAGES_H

#include "sb_link.h"

#include <stddef.h>

extern const char *const MSG_SERVER[];
extern const size_t MSG_SERVER_COUNT;
extern const char *const MSG_DEVICE[];
extern const size_t MSG_DEVICE_COUNT;
extern const char *const MSG_ODD[];
extern const size_t MSG_ODD_COUNT;

/* Every field of a parsed message that means something, as one line of text. */
#define MSG_STORY_SIZE 2400u
void msg_story(char *out, size_t cap, const sb_link_msg_t *m);

#endif /* FUZZ_MESSAGES_H */
