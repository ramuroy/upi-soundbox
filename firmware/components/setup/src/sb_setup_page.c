/* sb_setup_page.c - the set-up page. See sb_setup.h. */
#include "sb_setup.h"

#include <string.h>

typedef struct {
    sb_setup_emit_fn emit;
    void *ctx;
    bool ok;
} out_t;

static void text(out_t *o, const char *s)
{
    if (o->ok) {
        o->ok = o->emit(o->ctx, s, strlen(s));
    }
}

/* A network name can be any bytes a stranger's router sends. */
static void escaped(out_t *o, const char *s)
{
    for (; *s != '\0'; s++) {
        switch (*s) {
        case '&': text(o, "&amp;"); break;
        case '<': text(o, "&lt;"); break;
        case '>': text(o, "&gt;"); break;
        case '"': text(o, "&quot;"); break;
        case '\'': text(o, "&#39;"); break;
        default:
            if ((unsigned char)*s < 0x20u) {
                text(o, "?");
            } else if (o->ok) {
                o->ok = o->emit(o->ctx, s, 1u);
            }
            break;
        }
    }
}

static const char head[] =
    "<!doctype html><html lang=\"en\"><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>Soundbox Wi-Fi</title><style>"
    "body{font:18px sans-serif;margin:0 auto;padding:16px;max-width:480px;color:#111}"
    "input[type=text],input[type=password]{font-size:18px;width:100%;box-sizing:border-box;"
    "padding:12px;margin-top:4px;border:1px solid #888;border-radius:8px}"
    "button{font-size:20px;width:100%;padding:14px;margin-top:16px;border:0;border-radius:8px;"
    "background:#0b6b3a;color:#fff}"
    "button.n{background:#eee;color:#111;margin-top:8px;text-align:left}"
    ".w{color:#a00}</style>";

bool sb_setup_page(const sb_setup_t *s, const sb_setup_net_t *nets, size_t count,
                   sb_setup_emit_fn emit, void *ctx)
{
    out_t o = { emit, ctx, true };
    size_t i;

    if (s == NULL || emit == NULL || (nets == NULL && count > 0u)) {
        return false;
    }
    text(&o, head);
    text(&o, "<h1>Shop Wi-Fi</h1>");
    if (s->step == SB_SETUP_FAILED) {
        text(&o, "<p class=\"w\">");
        text(&o, sb_setup_why_text(s->why));
        text(&o, "</p>");
    }
    text(&o, "<form method=\"post\" action=\"/save\" autocomplete=\"off\">"
             "<input type=\"hidden\" name=\"k\" value=\"");
    text(&o, s->token);
    text(&o, "\">");
    /* Picking a network fills in the name field: one field is sent. */
    for (i = 0; i < count; i++) {
        if (nets[i].ssid[0] == '\0') {
            continue;
        }
        text(&o, "<button type=\"button\" class=\"n\" data-n=\"");
        escaped(&o, nets[i].ssid);
        text(&o, "\" onclick=\"document.getElementById('s').value=this.dataset.n\">");
        escaped(&o, nets[i].ssid);
        text(&o, nets[i].open ? " (open)" : "");
        text(&o, nets[i].rssi_dbm < -75 ? " - weak" : "");
        text(&o, "</button>");
    }
    text(&o, "<p>Network name<input type=\"text\" id=\"s\" name=\"s\" maxlength=\"32\" required "
             "autocapitalize=\"none\"></p>"
             "<p>Password<input type=\"password\" id=\"p\" name=\"p\" maxlength=\"64\"></p>"
             "<p><input type=\"checkbox\" onclick=\"document.getElementById('p').type="
             "this.checked?'text':'password'\"> Show password</p>"
             "<button>Connect</button></form>"
             "<p>5 GHz networks are not listed: the soundbox uses 2.4 GHz.</p></html>");
    return o.ok;
}

bool sb_setup_page_result(bool accepted, sb_setup_emit_fn emit, void *ctx)
{
    out_t o = { emit, ctx, true };

    if (emit == NULL) {
        return false;
    }
    text(&o, head);
    text(&o, accepted ? "<h1>Connecting</h1><p>Look at the soundbox. Its screen shows whether it "
                        "worked. Your phone may leave the soundbox's Wi-Fi now.</p></html>"
                      : "<h1>Not accepted</h1><p class=\"w\">Check the network name and the "
                        "password (8 characters or more).</p><p><a href=\"/\">Back</a></p></html>");
    return o.ok;
}
