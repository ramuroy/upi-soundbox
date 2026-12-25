/* sb_ws.c - see sb_ws.h. */
#include "sb_ws.h"

#include <stdatomic.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sb_link.h"
#include "sb_trust.h"
#include "sb_wsmsg.h"

#define PATH "/device/v1"
#define SUBPROTOCOL "upisb.v1"
#define NETWORK_TIMEOUT_MS 10000
#define CLOSE_TIMEOUT_MS 2000
#define TAKEN_TIMEOUT_MS 10000
#define TX_MAX (SB_LINK_TAG_LEN + SB_LINK_TX_PAYLOAD_MAX)

_Static_assert(TX_MAX >= SB_LINK_MAX_HANDSHAKE_TEXT, "the hello text fits a command");

typedef enum { CMD_CONNECT, CMD_TEXT, CMD_BINARY, CMD_PING, CMD_CLOSE } cmd_type_t;

typedef struct {
    cmd_type_t type;
    uint32_t conn;
    uint16_t code;
    uint16_t len;
    uint8_t data[TX_MAX];
} cmd_t;

static const char *TAG = "ws";
static sb_ws_event_fn on_event;
static char uri[160];
static QueueHandle_t commands;
static SemaphoreHandle_t taken;
static _Atomic uint32_t busy_since; /* ms, 0 = idle */

/* The connection in use. Written by the worker only while no client runs. */
static esp_websocket_client_handle_t client;
static uint32_t client_conn;
static bool subprotocol_ok; /* client task */
static bool redirected;     /* client task */
static uint16_t close_code; /* client task */
static atomic_bool reported_closed;
static sb_wsmsg_t rx; /* client task */

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool tell(sb_ws_event_type_t type, uint16_t code)
{
    sb_ws_event_t ev = { .type = type, .conn = client_conn, .code = code };

    ev.subprotocol_ok = subprotocol_ok && !redirected;
    if (type == SB_WS_TEXT || type == SB_WS_BINARY) {
        ev.data = rx.buf;
        ev.len = (uint16_t)rx.len;
    }
    return on_event(&ev);
}

static void tell_closed(uint16_t code)
{
    if (!atomic_exchange(&reported_closed, true)) {
        while (!tell(SB_WS_CLOSED, code)) {
            vTaskDelay(pdMS_TO_TICKS(20)); /* this one must arrive */
        }
    }
}

/* ---- the client's task ---------------------------------------------- */

/* "Name: value" as received, not NUL-terminated. */
static bool header_is(const char *line, int len, const char *name, const char *value)
{
    size_t n = strlen(name);
    size_t v;
    size_t l = len < 0 ? 0u : (size_t)len;

    if (l <= n || strncasecmp(line, name, n) != 0 || line[n] != ':') {
        return false;
    }
    if (value == NULL) {
        return true;
    }
    line += n + 1u;
    l -= n + 1u;
    while (l > 0u && (*line == ' ' || *line == '\t')) {
        line++;
        l--;
    }
    while (l > 0u && (line[l - 1u] == '\r' || line[l - 1u] == '\n' || line[l - 1u] == ' ')) {
        l--;
    }
    v = strlen(value);
    return l == v && memcmp(line, value, v) == 0;
}

static void on_data(const esp_websocket_event_data_t *d)
{
    sb_wsmsg_result_t r;

    if (atomic_load(&reported_closed)) {
        return;
    }
    if (d->op_code == 0x0A) {
        (void)tell(SB_WS_PONG, 0);
        return;
    }
    if (d->op_code == 0x08) {
        if (d->payload_offset == 0 && d->data_len >= 2) {
            const uint8_t *p = (const uint8_t *)d->data_ptr;

            close_code = (uint16_t)((p[0] << 8) | p[1]);
        }
        return;
    }
    if (d->op_code > 0x02 || d->data_len < 0 || d->payload_len < 0 || d->payload_offset < 0) {
        return; /* a ping: the client has answered it */
    }
    r = sb_wsmsg_feed(&rx, d->op_code, d->fin, (size_t)d->payload_len, (size_t)d->payload_offset,
                      (const uint8_t *)d->data_ptr, (size_t)d->data_len);
    if (r == SB_WSMSG_MORE) {
        return;
    }
    if (r == SB_WSMSG_DONE) {
        (void)xSemaphoreTake(taken, 0); /* left over from an earlier time-out */
        if (tell(rx.op == SB_WSMSG_TEXT ? SB_WS_TEXT : SB_WS_BINARY, 0) &&
            xSemaphoreTake(taken, pdMS_TO_TICKS(TAKEN_TIMEOUT_MS)) == pdTRUE) {
            return;
        }
        ESP_LOGE(TAG, "a message could not be handed over");
    }
    /* sb_link then asks for the close, which takes the socket down. */
    tell_closed(SB_LINK_CLOSE_ABNORMAL);
}

static void client_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const esp_websocket_event_data_t *d = data;

    (void)arg;
    (void)base;
    switch (id) {
    case WEBSOCKET_EVENT_HEADER_RECEIVED:
        if (header_is(d->data_ptr, d->data_len, "Sec-WebSocket-Protocol", SUBPROTOCOL)) {
            subprotocol_ok = true;
        } else if (header_is(d->data_ptr, d->data_len, "Location", NULL)) {
            /* The client library follows redirects by itself. This device
             * talks to its own host only: the link will refuse. */
            redirected = true;
        }
        break;
    case WEBSOCKET_EVENT_CONNECTED:
        (void)tell(SB_WS_OPEN, 0);
        break;
    case WEBSOCKET_EVENT_DATA:
        on_data(d);
        break;
    case WEBSOCKET_EVENT_ERROR:
        if (d->error_handle.error_type != WEBSOCKET_ERROR_TYPE_NONE) {
            ESP_LOGW(TAG, "connection %u: error %d, tls 0x%x, certificate flags 0x%x, http %d",
                     (unsigned)client_conn, d->error_handle.error_type,
                     (unsigned)-d->error_handle.esp_tls_stack_err,
                     (unsigned)d->error_handle.esp_tls_cert_verify_flags,
                     d->error_handle.esp_ws_handshake_status_code);
        }
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
    case WEBSOCKET_EVENT_FINISH:
        if (close_code == 0u && d->close_status_code > 0) {
            close_code = (uint16_t)d->close_status_code;
        }
        tell_closed(close_code != 0u ? close_code : SB_LINK_CLOSE_ABNORMAL);
        break;
    default:
        break;
    }
}

/* ---- the worker ----------------------------------------------------- */

static void drop_client(void)
{
    if (client != NULL) {
        /* No more events from this one: sb_link has forgotten it. */
        atomic_store(&reported_closed, true);
        xSemaphoreGive(taken);
        (void)esp_websocket_client_destroy(client); /* stops it first */
        client = NULL;
    }
}

static void do_connect(uint32_t conn)
{
    const esp_websocket_client_config_t cfg = {
        .uri = uri,
        .subprotocol = SUBPROTOCOL,
        .cert_pem = sb_trust_roots_pem(),
        /* sb_link owns reconnecting and pinging. */
        .disable_auto_reconnect = true,
        .disable_pingpong_discon = true,
        .ping_interval_sec = 24 * 3600,
        .network_timeout_ms = NETWORK_TIMEOUT_MS,
        .buffer_size = 2048,
        .task_name = "ws_client",
        .task_stack = 7168,
        .task_prio = 5,
        .keep_alive_enable = true,
    };

    drop_client();
    client_conn = conn;
    subprotocol_ok = false;
    redirected = false;
    close_code = 0;
    sb_wsmsg_reset(&rx);
    (void)xSemaphoreTake(taken, 0);
    atomic_store(&reported_closed, false);
    client = esp_websocket_client_init(&cfg);
    if (client == NULL ||
        esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, client_event, NULL) != ESP_OK ||
        esp_websocket_client_start(client) != ESP_OK) {
        ESP_LOGE(TAG, "the client did not start");
        tell_closed(SB_LINK_CLOSE_ABNORMAL);
        drop_client();
    }
}

static void do_send(const cmd_t *c)
{
    ws_transport_opcodes_t op = c->type == CMD_TEXT     ? WS_TRANSPORT_OPCODES_TEXT
                                : c->type == CMD_BINARY ? WS_TRANSPORT_OPCODES_BINARY
                                                        : WS_TRANSPORT_OPCODES_PING;
    int sent;

    if (client == NULL || c->conn != client_conn || atomic_load(&reported_closed)) {
        return;
    }
    sent = esp_websocket_client_send_with_opcode(client, op, c->len > 0u ? c->data : NULL, c->len,
                                                 pdMS_TO_TICKS(NETWORK_TIMEOUT_MS));
    if (sent < 0 || (op != WS_TRANSPORT_OPCODES_PING && sent != (int)c->len)) {
        ESP_LOGW(TAG, "connection %u: sending failed", (unsigned)c->conn);
        tell_closed(SB_LINK_CLOSE_ABNORMAL);
    }
}

static void do_close(uint32_t conn, uint16_t code)
{
    if (client == NULL || conn != client_conn) {
        return;
    }
    atomic_store(&reported_closed, true);
    xSemaphoreGive(taken);
    if (code != SB_LINK_CLOSE_ABNORMAL && esp_websocket_client_is_connected(client)) {
        (void)esp_websocket_client_close_with_code(client, code, NULL, 0,
                                                   pdMS_TO_TICKS(CLOSE_TIMEOUT_MS));
    }
    drop_client();
}

static void worker(void *arg)
{
    static cmd_t c;

    (void)arg;
    for (;;) {
        if (xQueueReceive(commands, &c, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        atomic_store(&busy_since, now_ms() | 1u);
        switch (c.type) {
        case CMD_CONNECT: do_connect(c.conn); break;
        case CMD_CLOSE: do_close(c.conn, c.code); break;
        case CMD_TEXT:
        case CMD_BINARY:
        case CMD_PING: do_send(&c); break;
        default: break;
        }
        atomic_store(&busy_since, 0u);
    }
}

/* ---- called by the application -------------------------------------- */

bool sb_ws_init(const char *host, sb_ws_event_fn fn)
{
    int n = snprintf(uri, sizeof uri, "wss://%s" PATH, host);

    if (n < 0 || n >= (int)sizeof uri || fn == NULL) {
        return false;
    }
    on_event = fn;
    commands = xQueueCreate(6, sizeof(cmd_t));
    taken = xSemaphoreCreateBinary();
    return commands != NULL && taken != NULL &&
           xTaskCreate(worker, "ws", 4096, NULL, 6, NULL) == pdPASS;
}

void sb_ws_taken(void)
{
    xSemaphoreGive(taken);
}

static bool command(cmd_type_t type, uint32_t conn, uint16_t code, const void *data, size_t len)
{
    static cmd_t c; /* only the application task gets here */

    if (len > sizeof c.data) {
        return false;
    }
    c.type = type;
    c.conn = conn;
    c.code = code;
    c.len = (uint16_t)len;
    if (len > 0u) {
        memcpy(c.data, data, len);
    }
    return xQueueSend(commands, &c, 0) == pdTRUE;
}

bool sb_ws_connect(uint32_t conn)
{
    return command(CMD_CONNECT, conn, 0, NULL, 0);
}

bool sb_ws_send(uint32_t conn, bool text, const void *data, size_t len)
{
    return command(text ? CMD_TEXT : CMD_BINARY, conn, 0, data, len);
}

bool sb_ws_ping(uint32_t conn)
{
    return command(CMD_PING, conn, 0, NULL, 0);
}

bool sb_ws_close(uint32_t conn, uint16_t code)
{
    return command(CMD_CLOSE, conn, code, NULL, 0);
}

uint32_t sb_ws_busy_ms(void)
{
    uint32_t since = atomic_load(&busy_since);

    /* The mark can be 1 ms ahead of the clock (its lowest bit is always set),
     * and the worker can set it between the two reads: then it is not late. */
    int32_t age = (int32_t)(now_ms() - since);

    return since == 0u || age < 0 ? 0u : (uint32_t)age;
}
