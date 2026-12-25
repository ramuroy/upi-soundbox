/* messages.c - see messages.h. */
#include "messages.h"

#include <stdio.h>

#define REF "\"ref\":\"00112233aabbccdd\""
#define SALE "\"sale\":\"s_01JG0000000000000000000000\""
#define UPI "\"upi\":\"upi://pay?pa=shop@bank&pn=Shop&tr=s_01JG&am=125.50&cu=INR\""
#define SHA "\"sha256\":\"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\""
#define CFG "\"cfg\":{\"payee\":\"Test Shop\",\"min\":100,\"max\":10000000,\"ttl\":300,\"lang\":\"en+hi\"}"

const char *const MSG_SERVER[] = {
    "{\"t\":\"ready\",\"time\":1798156800," CFG ",\"sale\":null}",
    "{\"t\":\"ready\",\"time\":1798156800," CFG ",\"sale\":{" SALE "," REF
    ",\"amount\":12550," UPI ",\"ttl\":120}}",
    "{\"t\":\"sale.qr\"," REF "," SALE ",\"amount\":12550," UPI ",\"ttl\":300}",
    "{\"t\":\"sale.rejected\"," REF ",\"code\":\"busy\"}",
    "{\"t\":\"sale.closed\"," SALE ",\"reason\":\"expired\"}",
    "{\"t\":\"sale.paid\",\"msg\":7," SALE "," REF ",\"amount\":12550,\"late\":false,\"age\":1}",
    "{\"t\":\"sale.paid\",\"msg\":8," SALE "," REF
    ",\"amount\":12550,\"late\":true,\"age\":601,\"payer\":\"ra***@okaxis\"}",
    "{\"t\":\"alert\",\"msg\":9,\"code\":\"mismatch\",\"amount\":5000}",
    "{\"t\":\"alert\",\"msg\":10,\"code\":\"orphan\",\"amount\":100}",
    "{\"t\":\"ota.offer\",\"version\":\"1.2.3\",\"url\":\"https://example.com/fw.bin\"," SHA
    ",\"size\":1500000}"
};
const size_t MSG_SERVER_COUNT = sizeof MSG_SERVER / sizeof MSG_SERVER[0];

const char *const MSG_DEVICE[] = {
    "{\"t\":\"sale.create\"," REF ",\"amount\":12550}",
    "{\"t\":\"sale.cancel\"," SALE "}",
    "{\"t\":\"ack\",\"msg\":7}",
    "{\"t\":\"status\",\"up\":3600,\"rssi\":-61,\"heap\":123456,\"power\":\"1500\","
    "\"reset\":\"poweron\",\"voice\":\"placeholder-1\"}",
    "{\"t\":\"ota.result\",\"version\":\"1.2.3\",\"ok\":false,\"detail\":\"rolled back\"}"
};
const size_t MSG_DEVICE_COUNT = sizeof MSG_DEVICE / sizeof MSG_DEVICE[0];

const char *const MSG_ODD[] = {
    "{}",
    "{\"t\":\"\"}",
    "{\"t\":null}",
    "{\"t\":\"challenge\",\"ns\":\"000102030405060708090a0b0c0d0e0f\"}",
    "{\"t\":\"welcome\",\"proof\":"
    "\"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\"}",
    "{\"t\":\"new.type\",\"a\":[1,-2.5e+3,true,{\"b\":[]}],\"c\":\"\\u20b9\\ud83d\\ude00\\n\"}",
    "{\"t\":\"alert\",\"\\u0074\":\"alert\",\"msg\":1,\"code\":\"orphan\",\"amount\":1}",
    " \t\r\n{ \"t\" : \"alert\" , \"msg\" : 1 , \"code\" : \"orphan\" , \"amount\" : 0 } \n",
    "{\"t\":\"x\",\"d\":[[[[[[[1]]]]]]]}",
    "{\"t\":\"x\",\"d\":[[[[[[[[1]]]]]]]]}",
    "{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{}}}}}}}}",
    "{\"t\":\"sale.closed\",\"sale\":\"\xE2\x82\xB9\xF0\x9F\x98\x80\",\"reason\":\"failed\"}"
};
const size_t MSG_ODD_COUNT = sizeof MSG_ODD / sizeof MSG_ODD[0];

static void sale_story(char *out, size_t cap, const sb_link_sale_t *s)
{
    snprintf(out, cap, "%s|%s|%llu|%s|%zu|%u", s->sale, s->ref, (unsigned long long)s->amount,
             s->upi, s->upi_len, (unsigned)s->ttl_s);
}

void msg_story(char *out, size_t cap, const sb_link_msg_t *m)
{
    char sale[1200] = "";
    char hex[65] = "";

    switch (m->type) {
    case SB_LINK_MSG_READY:
        if (m->u.ready.has_sale) {
            sale_story(sale, sizeof sale, &m->u.ready.sale);
        }
        snprintf(out, cap, "ready|%llu|%s|%llu|%llu|%u|%d|%s",
                 (unsigned long long)m->u.ready.time, m->u.ready.cfg.payee,
                 (unsigned long long)m->u.ready.cfg.min, (unsigned long long)m->u.ready.cfg.max,
                 (unsigned)m->u.ready.cfg.ttl_s, (int)m->u.ready.cfg.lang, sale);
        break;
    case SB_LINK_MSG_SALE_QR:
        sale_story(sale, sizeof sale, &m->u.sale_qr);
        snprintf(out, cap, "sale.qr|%s", sale);
        break;
    case SB_LINK_MSG_SALE_REJECTED:
        snprintf(out, cap, "sale.rejected|%s|%d", m->u.sale_rejected.ref,
                 (int)m->u.sale_rejected.code);
        break;
    case SB_LINK_MSG_SALE_CLOSED:
        snprintf(out, cap, "sale.closed|%s|%d", m->u.sale_closed.sale,
                 (int)m->u.sale_closed.reason);
        break;
    case SB_LINK_MSG_SALE_PAID:
        snprintf(out, cap, "sale.paid|%llu|%s|%s|%llu|%d|%u|%s",
                 (unsigned long long)m->u.sale_paid.msg, m->u.sale_paid.sale,
                 m->u.sale_paid.ref, (unsigned long long)m->u.sale_paid.amount,
                 (int)m->u.sale_paid.late, (unsigned)m->u.sale_paid.age_s,
                 m->u.sale_paid.has_payer ? m->u.sale_paid.payer : "");
        break;
    case SB_LINK_MSG_ALERT:
        snprintf(out, cap, "alert|%llu|%d|%llu", (unsigned long long)m->u.alert.msg,
                 (int)m->u.alert.code, (unsigned long long)m->u.alert.amount);
        break;
    case SB_LINK_MSG_OTA_OFFER:
        sb_link_hex(m->u.ota_offer.sha256, 32, hex);
        snprintf(out, cap, "ota.offer|%s|%s|%s|%u", m->u.ota_offer.version, m->u.ota_offer.url,
                 hex, (unsigned)m->u.ota_offer.size);
        break;
    default: snprintf(out, cap, "?"); break;
    }
}
