/*
 * sb_net.h - the shop's Wi-Fi, and the device's own access point for set-up.
 *
 * Station: after sb_net_join() it keeps trying, for as long as it takes, with
 * a pause of 1 to 30 seconds between attempts.
 *
 * Set-up (decision UP-022): an access point with WPA2 and a web page on it,
 * while the station keeps working beside it. What to do when is decided by
 * the setup component in the application task; this module reports events and
 * serves the page from a copy of the set-up's state.
 *
 * The callback runs in system tasks: hand the event to the application task
 * and return.
 */
#ifndef SB_NET_H
#define SB_NET_H

#include "sb_setup.h"

typedef enum {
    SB_NET_UP = 0,      /* the device has an address */
    SB_NET_DOWN,        /* it had one and lost it */
    SB_NET_JOIN_FAILED, /* why; trying goes on unless sb_net_leave() is called */
    SB_NET_PHONE_ON,    /* a phone joined the access point */
    SB_NET_PHONE_OFF,   /* the last one left it */
    SB_NET_FORM         /* a valid form came in: sb_net_take_form() */
} sb_net_event_type_t;

typedef struct {
    sb_net_event_type_t type;
    sb_setup_why_t why;
} sb_net_event_t;

typedef void (*sb_net_event_fn)(const sb_net_event_t *ev);

/* Start the radio. Random numbers are good only after this: the hardware
 * generator takes its noise from the radio. */
bool sb_net_init(sb_net_event_fn on_event);

void sb_net_join(const sb_setup_form_t *net);
void sb_net_leave(void);

/* Open the access point and the page. Starts a scan for the list. */
bool sb_net_setup_open(const sb_setup_t *s);
/* Give the page the current state (after every change of step). */
void sb_net_setup_update(const sb_setup_t *s);
void sb_net_setup_close(void);
/* The form behind SB_NET_FORM; once. */
bool sb_net_take_form(sb_setup_form_t *out);
#define SB_NET_PAGE_URL "http://192.168.4.1/"

/* Lower transmit power on a weak USB source. Any task may call it. */
void sb_net_limit_power(bool limited);

/* Switch the radio off for good, until a restart (board rule F4). */
void sb_net_radio_off(void);

/* Name of the network joined ("" when none) and its signal, 0 if unknown. */
void sb_net_status(char ssid[SB_SETUP_SSID_SIZE], int8_t *rssi_dbm);

#endif /* SB_NET_H */
