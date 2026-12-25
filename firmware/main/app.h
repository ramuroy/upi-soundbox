/*
 * app.h - the application task. It alone calls sb_link, sb_sale, sb_menu,
 * sb_setup and sb_update, none of which has a lock. Everything else reaches
 * it through one queue.
 */
#ifndef APP_H
#define APP_H

#include <stdbool.h>

typedef enum {
    APP_OK = 0,
    APP_FAULT_STORAGE,  /* NVS cannot be opened */
    APP_FAULT_IDENTITY, /* no device ID or host name: not provisioned */
    APP_FAULT_KEY,      /* no usable device key */
    APP_FAULT_OPEN      /* release build: the chip is not protected (sb_lockdown.h) */
} app_fault_t;

/* Start the task. On a fault it only shows the fault. detail: more words for
 * the screen, a constant, or NULL. */
bool app_start(app_fault_t fault, const char *detail);

#endif /* APP_H */
