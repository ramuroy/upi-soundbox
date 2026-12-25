/* sb_portal.h - the web server of the set-up page (private to sb_net). */
#ifndef SB_PORTAL_H
#define SB_PORTAL_H

#include "sb_net.h"

#define SB_PORTAL_MAX_NETS 16u

bool sb_portal_init(void);
bool sb_portal_start(sb_net_event_fn on_event);
void sb_portal_stop(void);
void sb_portal_set_state(const sb_setup_t *s);
void sb_portal_set_nets(const sb_setup_net_t *nets, size_t count);
bool sb_portal_take_form(sb_setup_form_t *out);

#endif /* SB_PORTAL_H */
