/*
 * sb_portal.c - the set-up page: GET / shows it, POST /save takes the form.
 * Everything else is sent to the page. Handlers run in the web server's task
 * and see only copies, guarded by a mutex.
 */
#include "sdkconfig.h"

#include "sb_portal.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif_ip_addr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "mbedtls/platform_util.h"

static const char *TAG = "portal";
static SemaphoreHandle_t lock;
static httpd_handle_t server;
static sb_net_event_fn notify;
static sb_setup_t state;
static sb_setup_net_t nets[SB_PORTAL_MAX_NETS];
static size_t net_count;
static sb_setup_form_t form;
static bool have_form;
static atomic_bool stopping; /* the handlers give up at the next piece */

/* The page goes out in pieces of this size, not in dozens of tiny ones. */
typedef struct {
    httpd_req_t *req;
    size_t len;
    char text[512];
} out_t;

static bool flush(out_t *o)
{
    bool ok = o->len == 0u ||
              (!atomic_load(&stopping) &&
               httpd_resp_send_chunk(o->req, o->text, (ssize_t)o->len) == ESP_OK);

    o->len = 0;
    return ok;
}

static bool emit(void *ctx, const char *text, size_t len)
{
    out_t *o = ctx;

    while (len > 0u) {
        size_t n = sizeof o->text - o->len;

        n = len < n ? len : n;
        memcpy(o->text + o->len, text, n);
        o->len += n;
        text += n;
        len -= n;
        if (o->len == sizeof o->text && !flush(o)) {
            return false;
        }
    }
    return true;
}

static void headers(httpd_req_t *req)
{
    (void)httpd_resp_set_type(req, "text/html; charset=utf-8");
    (void)httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    (void)httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
}

static esp_err_t finish(out_t *o, bool ok)
{
    return ok && flush(o) && httpd_resp_send_chunk(o->req, NULL, 0) == ESP_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t get_page(httpd_req_t *req)
{
    static sb_setup_net_t shown[SB_PORTAL_MAX_NETS]; /* one server task */
    sb_setup_t s;
    size_t n;
    out_t o = { .req = req };
    esp_err_t err;

    xSemaphoreTake(lock, portMAX_DELAY);
    s = state;
    n = net_count;
    memcpy(shown, nets, sizeof shown);
    xSemaphoreGive(lock);
    headers(req);
    err = finish(&o, sb_setup_page(&s, shown, n, emit, &o));
    mbedtls_platform_zeroize(&s, sizeof s);
    return err;
}

static esp_err_t post_form(httpd_req_t *req)
{
    static char body[SB_SETUP_FORM_MAX];
    sb_setup_form_t got;
    out_t o = { .req = req };
    size_t have = 0;
    bool ok = req->content_len <= sizeof body;

    while (ok && have < req->content_len) {
        int n = httpd_req_recv(req, body + have, req->content_len - have);

        if (n <= 0 || atomic_load(&stopping)) {
            mbedtls_platform_zeroize(body, sizeof body);
            return ESP_FAIL; /* gone: close the connection */
        }
        have += (size_t)n;
    }
    if (ok) {
        xSemaphoreTake(lock, portMAX_DELAY);
        ok = sb_setup_parse_form(&state, body, have, &got);
        if (ok) {
            form = got;
            have_form = true;
        }
        xSemaphoreGive(lock);
    }
    mbedtls_platform_zeroize(body, sizeof body);
    mbedtls_platform_zeroize(&got, sizeof got);
    ESP_LOGI(TAG, "form %s", ok ? "accepted" : "refused");
    headers(req);
    if (!ok) {
        (void)httpd_resp_set_status(req, "400 Bad Request");
    }
    if (finish(&o, sb_setup_page_result(ok, emit, &o)) != ESP_OK && !ok) {
        return ESP_FAIL;
    }
    if (ok) {
        const sb_net_event_t ev = { .type = SB_NET_FORM };

        notify(&ev); /* after the answer: the phone may lose us now */
    }
    return ESP_OK;
}

#ifndef CONFIG_SB_BUILD_QEMU
/* The IPv4 address in a socket address, also one inside an IPv6 address. 0: none. */
static uint32_t ip4_of(const struct sockaddr_storage *a)
{
    if (a->ss_family == AF_INET) {
        return ((const struct sockaddr_in *)a)->sin_addr.s_addr;
    }
    if (a->ss_family == AF_INET6) {
        return ((const struct sockaddr_in6 *)a)->sin6_addr.un.u32_addr[3];
    }
    return 0;
}

/* Only phones on the device's own access point: for a few seconds the device
 * is also in the shop's network, whose guests have no business here. The
 * address called is not proof enough: lwIP also takes a packet for the access
 * point's address that comes in from the shop's network. So the caller must
 * have an access-point address too: the answers then go out there, and a
 * caller elsewhere never completes the connection. */
static esp_err_t only_own_network(httpd_handle_t hd, int fd)
{
    const uint32_t own = ESP_IP4TOADDR(192, 168, 4, 1); /* ESP-IDF's address for the AP */
    const uint32_t mask = ESP_IP4TOADDR(255, 255, 255, 0);
    struct sockaddr_storage called = { 0 };
    struct sockaddr_storage caller = { 0 };
    socklen_t called_len = sizeof called;
    socklen_t caller_len = sizeof caller;

    (void)hd;
    if (getsockname(fd, (struct sockaddr *)&called, &called_len) != 0 ||
        getpeername(fd, (struct sockaddr *)&caller, &caller_len) != 0) {
        return ESP_FAIL;
    }
    return ip4_of(&called) == own && (ip4_of(&caller) & mask) == (own & mask) ? ESP_OK : ESP_FAIL;
}
#endif

static esp_err_t to_page(httpd_req_t *req, httpd_err_code_t why)
{
    (void)why;
    (void)httpd_resp_set_status(req, "302 Found");
    (void)httpd_resp_set_hdr(req, "Location", SB_NET_PAGE_URL);
    return httpd_resp_send(req, NULL, 0);
}

bool sb_portal_init(void)
{
    lock = xSemaphoreCreateMutex();
    return lock != NULL;
}

bool sb_portal_start(sb_net_event_fn on_event)
{
    static const httpd_uri_t page = { .uri = "/", .method = HTTP_GET, .handler = get_page };
    static const httpd_uri_t save = { .uri = "/save", .method = HTTP_POST, .handler = post_form };
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

    if (server != NULL) {
        return true;
    }
    notify = on_event;
    atomic_store(&stopping, false);
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 6144;
    /* Closing the page waits for the piece that is under way: twice this at
     * most. A phone that has walked off must not hold it longer than the
     * watchdogs allow. */
    cfg.recv_wait_timeout = 2;
    cfg.send_wait_timeout = 2;
#ifndef CONFIG_SB_BUILD_QEMU
    cfg.open_fn = only_own_network;
#endif
    if (httpd_start(&server, &cfg) != ESP_OK) {
        server = NULL;
        return false;
    }
    return httpd_register_uri_handler(server, &page) == ESP_OK &&
           httpd_register_uri_handler(server, &save) == ESP_OK &&
           httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, to_page) == ESP_OK;
}

void sb_portal_stop(void)
{
    if (server != NULL) {
        atomic_store(&stopping, true);
        (void)httpd_stop(server);
        server = NULL;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    mbedtls_platform_zeroize(&state, sizeof state);
    mbedtls_platform_zeroize(&form, sizeof form);
    have_form = false;
    net_count = 0;
    xSemaphoreGive(lock);
}

void sb_portal_set_state(const sb_setup_t *s)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    state = *s;
    xSemaphoreGive(lock);
}

void sb_portal_set_nets(const sb_setup_net_t *list, size_t count)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    net_count = count < SB_PORTAL_MAX_NETS ? count : SB_PORTAL_MAX_NETS;
    memcpy(nets, list, net_count * sizeof nets[0]);
    xSemaphoreGive(lock);
}

bool sb_portal_take_form(sb_setup_form_t *out)
{
    bool ok;

    xSemaphoreTake(lock, portMAX_DELAY);
    ok = have_form;
    if (ok) {
        *out = form;
        mbedtls_platform_zeroize(&form, sizeof form);
        have_form = false;
    }
    xSemaphoreGive(lock);
    return ok;
}
