/*
 * sb_ws.h - the WebSocket under sb_link: wss:// only, certificate and host
 * name checked against the project's trust roots (sb_trust).
 *
 * Threads. sb_link lives in the application task and must never wait for the
 * network. So every call here only puts a command in a queue; a worker task
 * carries it out. What arrives is reported through a callback, which runs in
 * the WebSocket client's own task.
 *
 * Every connection has the number sb_link gave it, and every event carries
 * that number.
 */
#ifndef SB_WS_H
#define SB_WS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SB_WS_OPEN = 0, /* subprotocol_ok says whether the server chose upisb.v1 */
    SB_WS_TEXT,     /* data, len */
    SB_WS_BINARY,   /* data, len */
    SB_WS_PONG,
    SB_WS_CLOSED    /* code: the peer's close code, or 1006; certificate_time.
                     * Once per connection. */
} sb_ws_event_type_t;

typedef struct {
    sb_ws_event_type_t type;
    uint32_t conn;
    bool subprotocol_ok;
    uint16_t code;
    uint16_t len;
    const uint8_t *data;
    uint64_t certificate_time; /* sb_trust_certificate_time() */
} sb_ws_event_t;

/*
 * Must hand the event to the application task and return. For TEXT and
 * BINARY the data stays valid until the application calls sb_ws_taken():
 * nothing more is read from the network before that, so a fast server cannot
 * fill the device's memory. Return false if the event could not be queued;
 * the connection is then closed.
 */
typedef bool (*sb_ws_event_fn)(const sb_ws_event_t *ev);

/* host: "name" or "name:port". Both pointers must stay valid. */
bool sb_ws_init(const char *host, sb_ws_event_fn on_event);

/* The application has finished with the data of a TEXT or BINARY event. */
void sb_ws_taken(void);

/* Queue a command. False when the queue is full or the data is too long. */
bool sb_ws_connect(uint32_t conn);
bool sb_ws_send(uint32_t conn, bool text, const void *data, size_t len);
bool sb_ws_ping(uint32_t conn);
bool sb_ws_close(uint32_t conn, uint16_t code);

/* How long the worker has been busy with one command, in ms; 0 when idle.
 * Far more than the network time-outs means that it hangs. */
uint32_t sb_ws_busy_ms(void);
#define SB_WS_HUNG_MS 90000u

#endif /* SB_WS_H */
