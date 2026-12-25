/*
 * sb_net_qemu.c - the network inside QEMU: its emulated Ethernet card. Only
 * in the QEMU build.
 *
 * "Wi-Fi" is acted: joining a network called "qemu" succeeds, any other name
 * is not found. The set-up page is the real one, served over the Ethernet.
 */
#include "sdkconfig.h"

#ifndef CONFIG_SB_BUILD_QEMU
#error "sb_net_qemu.c belongs to the QEMU build only."
#endif

#include <stdatomic.h>
#include <string.h>

#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "sb_net.h"
#include "sb_portal.h"

static const char *TAG = "net";
static sb_net_event_fn on_event;
static atomic_bool has_addr;
static atomic_bool joined;

static void tell(sb_net_event_type_t type, sb_setup_why_t why)
{
    const sb_net_event_t ev = { .type = type, .why = why };

    on_event(&ev);
}

static void event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        atomic_store(&has_addr, true);
        if (atomic_load(&joined)) {
            tell(SB_NET_UP, SB_SETUP_WHY_NONE);
        }
    } else if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        if (atomic_exchange(&has_addr, false) && atomic_load(&joined)) {
            tell(SB_NET_DOWN, SB_SETUP_WHY_NONE);
        }
    }
}

bool sb_net_init(sb_net_event_fn fn)
{
    const esp_netif_config_t ncfg = ESP_NETIF_DEFAULT_ETH();
    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    esp_eth_handle_t eth = NULL;
    esp_netif_t *netif;

    on_event = fn;
    phy_cfg.autonego_timeout_ms = 100;
    if (!sb_portal_init() || esp_netif_init() != ESP_OK ||
        esp_event_loop_create_default() != ESP_OK) {
        return false;
    }
    netif = esp_netif_new(&ncfg);
    esp_eth_config_t cfg =
        ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_cfg), esp_eth_phy_new_generic(&phy_cfg));

    if (netif == NULL || esp_eth_driver_install(&cfg, &eth) != ESP_OK ||
        esp_netif_attach(netif, esp_eth_new_netif_glue(eth)) != ESP_OK ||
        esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, event, NULL) != ESP_OK ||
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, event, NULL) != ESP_OK) {
        return false;
    }
    return esp_eth_start(eth) == ESP_OK;
}

void sb_net_join(const sb_setup_form_t *net)
{
    ESP_LOGI(TAG, "QEMU: joining \"%s\"", net->ssid);
    if (strcmp(net->ssid, "qemu") != 0) {
        tell(SB_NET_JOIN_FAILED, SB_SETUP_WHY_NOT_FOUND); /* and the retry */
        tell(SB_NET_JOIN_FAILED, SB_SETUP_WHY_NOT_FOUND);
        return;
    }
    atomic_store(&joined, true);
    if (atomic_load(&has_addr)) {
        tell(SB_NET_UP, SB_SETUP_WHY_NONE);
    }
}

void sb_net_leave(void)
{
    if (atomic_exchange(&joined, false) && atomic_load(&has_addr)) {
        tell(SB_NET_DOWN, SB_SETUP_WHY_NONE);
    }
}

bool sb_net_setup_open(const sb_setup_t *s)
{
    static const sb_setup_net_t nets[] = { { "qemu", -40, false }, { "Other <Shop>", -80, true } };
    bool ok;

    sb_portal_set_state(s);
    sb_portal_set_nets(nets, sizeof nets / sizeof nets[0]);
    ok = sb_portal_start(on_event);
    tell(SB_NET_PHONE_ON, SB_SETUP_WHY_NONE);
    return ok;
}

void sb_net_setup_update(const sb_setup_t *s)
{
    sb_portal_set_state(s);
}

void sb_net_setup_close(void)
{
    sb_portal_stop();
}

bool sb_net_take_form(sb_setup_form_t *out)
{
    return sb_portal_take_form(out);
}

void sb_net_limit_power(bool low)
{
    ESP_LOGI(TAG, "QEMU: transmit power %s", low ? "limited" : "full");
}

void sb_net_status(char ssid[SB_SETUP_SSID_SIZE], int8_t *rssi_dbm)
{
    memcpy(ssid, atomic_load(&joined) ? "qemu" : "", atomic_load(&joined) ? 5u : 1u);
    *rssi_dbm = atomic_load(&joined) ? -40 : 0;
}

void sb_net_radio_off(void)
{
}
