#!/usr/bin/env python3
"""Mutation check: apply one deliberate fault at a time to a scratch copy of
firmware/ and see whether the host tests notice. Prints one line per fault.

The project tree is never touched. Name part of a fault to run only that one:
    python3 py/fault_injection.py "tag check"
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

SRC = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))
MIR = os.path.join(tempfile.mkdtemp(prefix='sb-faults-'), 'mirror')

L = 'firmware/components/link/src/sb_link.c'
J = 'firmware/components/link/src/sb_json.c'
S = 'firmware/components/sale/src/sb_sale.c'
A = 'firmware/components/amount/src/sb_amount.c'
LH = 'firmware/components/link/include/sb_link.h'
SH = 'firmware/components/sale/include/sb_sale.h'
N = 'firmware/components/announce/src/sb_announce.c'

M = [
 ('link: tag check skipped', L, '    if (!match) {\n        l->stat_frames_bad++;', '    if (!match && l->rx_seq > 1000000u) {\n        l->stat_frames_bad++;'),
 ('link: rx counter not advanced', L, '    l->rx_seq++;\n    l->stat_frames_ok++;', '    l->stat_frames_ok++;'),
 ('link: tx counter advanced by 2', L, '    l->tx_seq++;\n    return true;', '    l->tx_seq += 2u;\n    return true;'),
 ('link: tx counter advanced on failed send', L, '    if (!l->io.send_binary(l->io.ctx, conn, l->tx, SB_LINK_TAG_LEN + n)) {\n        link_down(', '    if (!l->io.send_binary(l->io.ctx, conn, l->tx, SB_LINK_TAG_LEN + n)) {\n        l->tx_seq++;\n        return false;\n        link_down('),
 ('link: server direction byte = device byte', L, '#define DIR_SERVER 0x53u', '#define DIR_SERVER 0x44u'),
 ('link: ct_equal ignores the last byte', L, '    for (i = 0; i < n; i++) {\n        diff =', '    for (i = 0; i + 1u < n; i++) {\n        diff ='),
 ('link: duplicate (equal number) delivered again', L, 'if (l->has_handled && msg <= l->handled_msg) {', 'if (l->has_handled && msg < l->handled_msg) {'),
 ('link: ack although the store failed', L, '        l->store_again_at = now + SB_LINK_STORE_RETRY_MS; /* and no ack until then */', '        (void)send_ack(l, l->waiting[0].msg, now);\n        l->store_again_at = now + SB_LINK_STORE_RETRY_MS;'),
 ('link: duplicate acked while it is still announced', L, '            l->stat_duplicates++; /* still being announced: no ack before the end */', '            (void)send_ack(l, msg, now);'),
 ('link: session key not wiped', L, '    sb_link_wipe(l->k_s, sizeof l->k_s);\n', ''),
 ('link: wrong server proof accepted', L, '    if (!match) {\n        link_down(l, SB_LINK_DOWN_NOT_VERIFIED', '    if (!match && l->conn > 1000000u) {\n        link_down(l, SB_LINK_DOWN_NOT_VERIFIED'),
 ('link: session-key label changed', L, '"upisb1/session-key"', '"upisb1/session-kez"'),
 ('link: device-proof label changed', L, '"upisb1/device-proof"', '"upisb1/device-proog"'),
 ('link: max frame + 1 accepted', L, 'len > SB_LINK_MAX_FRAME) {', 'len > SB_LINK_MAX_FRAME + 1u) {'),
 ('link: 33-byte frame reaches the tag check', L, 'len < SB_LINK_MIN_FRAME ||', 'len < SB_LINK_MIN_FRAME - 1u ||'),
 ('link: text after handshake ignored', L, '        l->stat_frames_bad++;\n        link_down(l, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED, now);\n        return;\n    }\n    if (data == NULL || len == 0u || len > SB_LINK_MAX_HANDSHAKE_TEXT', '        return;\n    }\n    if (data == NULL || len == 0u || len > SB_LINK_MAX_HANDSHAKE_TEXT'),
 ('link: jitter range one short', L, 'v % (2u * SB_LINK_JITTER_PERMILLE + 1u)', 'v % (2u * SB_LINK_JITTER_PERMILLE)'),
 ('link: back-off reset needs more than 60 s', L, 'now - l->verified_at >= SB_LINK_STABLE_MS', 'now - l->verified_at > SB_LINK_STABLE_MS'),
 ('link: 4401 uses the back-off table', L, '        delay = SB_LINK_RETRY_REFUSED_MS;', '        delay = backoff_delay(l);'),
 ('link: 4429 uses the back-off table', L, '        delay = SB_LINK_RETRY_RATE_MS;', '        delay = backoff_delay(l);'),
 ('link: events of other connections accepted', L, 'return l != NULL && conn == l->conn && l->state >= SB_LINK_CONNECTING;', 'return l != NULL && (conn == l->conn || conn != 0u) && l->state >= SB_LINK_CONNECTING;'),
 ('link: upper-case hex accepted', L, "return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');", "return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');"),
 ('link: sale.paid amount 0 accepted', L, '!f_amount(obj, "amount", 1u, &m->u.sale_paid.amount)', '!f_amount(obj, "amount", 0u, &m->u.sale_paid.amount)'),
 ('link: unknown t closes the connection', L, '        return 0; /* rule 3: an unknown "t" is ignored */', '        return -1;'),
 ('link: pong timeout 20 s', L, 'l->pong_deadline = now + SB_LINK_PONG_TIMEOUT_MS;', 'l->pong_deadline = now + SB_LINK_PING_INTERVAL_MS;'),
 ('link: upi prefix not checked', L, 'return s->upi_len >= 6u && memcmp(s->upi, "upi://", 6) == 0;', 'return true;'),
 ('link: hello says v 2', L, 'sb_json_w_uint(&w, "v", 1u);', 'sb_json_w_uint(&w, "v", 2u);'),
 ('link: sale.create allowed before ready', L, 'if (l == NULL || l->state != SB_LINK_READY || !sb_link_is_hex(ref, SB_LINK_ID_HEX) ||', 'if (l == NULL || l->state < SB_LINK_SYNCING || !sb_link_is_hex(ref, SB_LINK_ID_HEX) ||'),
 ('link: reconnect planned from an old time', L, '    return l->seen_now;', '    return l->verified_at;'),
 ('link: payer over 32 characters accepted', L, 'SB_LINK_NAME_CHARS, sizeof m->u.sale_paid.payer - 1u, true, NULL)) {', 'SB_LINK_NAME_CHARS + 1u, sizeof m->u.sale_paid.payer - 1u, true, NULL)) {'),
 ('link: ack and store at delivery, not at the end', L, '    l->waiting_count++;\n    l->io.deliver(l->io.ctx, &l->rx_msg);', '    l->waiting_count++;\n    l->io.deliver(l->io.ctx, &l->rx_msg);\n    sb_link_handled(l, msg, now);'),
 ('link: a later end covers an earlier message', L, '    while (done < l->waiting_count && l->waiting[done].done) {\n        done++;\n    }', '    for (i = 0; i < l->waiting_count; i++) {\n        done = l->waiting[i].done ? i + 1u : done;\n    }'),
 ('link: the 65th message is passed over', L, '        link_down(l, SB_LINK_DOWN_BEHIND, SB_LINK_CLOSE_NORMAL, now);\n        return;', '        return;'),
 ('link: handshake timeout never fires', L, '            link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_HS_TIMEOUT, now);\n            return;', '            return;'),
 ('link: no-subprotocol accepted', L, '    if (!subprotocol_ok) {', '    if (!subprotocol_ok && conn > 1000000u) {'),
 ('link: status not sent after ready', L, '    if (l->io.get_status(l->io.ctx, &st) && build_status(l, &st, &n)) {\n        (void)send_frame(l, n, now);\n    }\n}\n\n/* ---- events', '    if (l->io.get_status(l->io.ctx, &st) && build_status(l, &st, &n)) {\n        (void)n;\n    }\n}\n\n/* ---- events'),
 ('link: ping interval 30 s (header)', LH, '#define SB_LINK_PING_INTERVAL_MS 20000u', '#define SB_LINK_PING_INTERVAL_MS 30000u'),
 ('link: max payload 4097 (header)', LH, '#define SB_LINK_MAX_PAYLOAD 4096u', '#define SB_LINK_MAX_PAYLOAD 4097u'),

 ('sale: R1 not checked for sale.qr', S, '    if (q->amount != s->amount) {', '    if (q->amount != s->amount && s->amount == 0u) {'),
 ('sale: R1 not checked for sale.paid', S, '    if (past != NULL && past->amount != amount) {', '    if (past != NULL && past->amount != amount && amount == 0u) {'),
 ('sale: voice at 600 s refused', S, 'm->u.sale_paid.age_s <= SB_SALE_VOICE_MAX_AGE_S', 'm->u.sale_paid.age_s < SB_SALE_VOICE_MAX_AGE_S'),
 ('sale: voice whatever the age', S, 'm->u.sale_paid.age_s <= SB_SALE_VOICE_MAX_AGE_S', 'true'),
 ('sale: countdown zero says not paid', S, '            s->state = SB_SALE_CHECKING;\n            s->dirty = true;\n        } else if (seconds_left', '            enter_closed(s, SB_SALE_END_EXPIRED, now);\n        } else if (seconds_left'),
 ('sale: link down while showing ends the sale', S, '    s->create_sent = false;\n    s->cancel_sent = false;\n    flush(s, now);', '    s->create_sent = false;\n    s->cancel_sent = false;\n    if (s->state == SB_SALE_SHOWING) {\n        enter_closed(s, SB_SALE_END_FAILED, now);\n    }\n    flush(s, now);'),
 ('sale: Cancel leaves at once', S, '            s->cancel_wanted = true;\n            s->dirty = true;\n            try_send_cancel(s);', '            s->cancel_wanted = true;\n            s->dirty = true;\n            try_send_cancel(s);\n            enter_idle(s);'),
 ('sale: Repeat works while a customer is asked to pay', S, '    if (s->state != SB_SALE_IDLE && s->state != SB_SALE_PAID && s->state != SB_SALE_CLOSED) {\n        return;\n    }\n', ''),
 ('sale: Repeat remembers for ever', S, 'if (!s->has_last || now - s->last_at >= SB_SALE_REPEAT_MS) {', 'if (!s->has_last) {'),
 ('sale: a repeat says received', S, '        kind = SB_VOICE_LAST_PAYMENT; /* never', '        (void)0; /* never'),
 ('sale: alert speaks an amount', S, 'say(s, kind, m->u.alert.amount, m->u.alert.msg, true, false);', 'say(s, kind, m->u.alert.amount, m->u.alert.msg, true, true);'),
 ('sale: late payment announced as on time', S, 'sb_sale_say_t kind = m->u.sale_paid.late ? SB_SALE_SAY_LATE_PAYMENT : SB_SALE_SAY_PAYMENT;', 'sb_sale_say_t kind = SB_SALE_SAY_PAYMENT;'),
 ('sale: ready without the sale ignored while showing', S, '            enter_closed(s, told ? end_of(m->u.ready.closed_reason) : SB_SALE_END_UNKNOWN, now);', '            (void)told;'),
 ('sale: a missing sale is called not paid', S, ': SB_SALE_END_UNKNOWN, now);', ': SB_SALE_END_EXPIRED, now);'),
 ('sale: QR too long accepted', S, 'q->upi_len > s->qr_max || ', ''),
 ('sale: one reference remembered twice', S, '    if (recall(s, ref) != NULL) {\n        return;\n    }\n', ''),
 ('sale: re-listed sale takes the server amount', S, 's->amount = past != NULL ? past->amount : open->amount;', 's->amount = past != NULL ? open->amount : open->amount;'),
 ('sale: paid for another sale id accepted', S, "    if (on_screen && s->sale_id[0] != '\\0' && !streq(m->u.sale_paid.sale, s->sale_id)) {", '    if (on_screen && s->sale_id[0] == 35) {'),
 ('sale: sale.closed of another sale accepted', S, " ||\n        s->sale_id[0] == '\\0' || !streq(m->u.sale_closed.sale, s->sale_id)) {", ') {'),
 ('sale: rejection of another ref accepted', S, 'if (s->state != SB_SALE_REQUESTING || !streq(m->u.sale_rejected.ref, s->ref)) {', 'if (s->state != SB_SALE_REQUESTING) {'),
 ('sale: paid announced twice', S, '    say(s, kind, amount, msg, voice, true);', '    say(s, kind, amount, msg, voice, true);\n    say(s, kind, amount, msg, true, true);'),
 ('sale: sale.qr puts PAID on the screen', S, "    s->state = q->ttl_s > 0u ? SB_SALE_SHOWING : SB_SALE_CHECKING;", "    s->state = q->ttl_s > 0u ? SB_SALE_SHOWING : SB_SALE_PAID;"),
 ('sale: stray QR not cancelled', S, "        /* Nothing on this screen will show it: do not leave it payable. */\n        cancel_at_server(s, q->sale);", "        (void)q;"),
 ('sale: request not re-sent after reconnect', S, "            try_send_create(s);\n            s->deadline = now + SB_SALE_REQUEST_TIMEOUT_MS;", "            s->deadline = now + SB_SALE_REQUEST_TIMEOUT_MS;"),
 ('sale: new ref on re-send', S, "    if (s->online && !s->create_sent) {\n        s->create_sent =", "    if (s->online && !s->create_sent) {\n        s->ref[0] = (char)(s->ref[0] == 'a' ? 'b' : 'a');\n        s->create_sent ="),
 ('sale: PAID shown 6 s (header)', SH, '#define SB_SALE_PAID_SHOW_MS 5000u', '#define SB_SALE_PAID_SHOW_MS 6000u'),
 ('sale: request timeout 9 s (header)', SH, '#define SB_SALE_REQUEST_TIMEOUT_MS 10000u', '#define SB_SALE_REQUEST_TIMEOUT_MS 9000u'),
 ('sale: clips for a wrong amount', S, '        amount = what->amount;\n    }\n    if (what->test) {', '        amount = what->amount + 1u;\n    }\n    if (what->test) {'),
 ('sale: countdown rounds down', S, 'secs = (ms + 999u) / 1000u;', 'secs = ms / 1000u;'),

 ('announce: handled when it starts', N, '    a->playing = a->io.play(a->io.ctx, &next, sb_announce_limits(a));', '    a->playing = a->io.play(a->io.ctx, &next, sb_announce_limits(a));\n    a->io.handled(a->io.ctx, next.what.msg);'),
 ('announce: a sound cut short counts as heard', N, '    a->playing = false;\n    if (heard) {', '    a->playing = false;\n    heard = true;\n    if (heard) {'),
 ('announce: no note before the sound', N, '    a->note.msg = next.what.msg;\n    write_note(a);', '    a->note.msg = next.what.msg;'),
 ('announce: the note stays after the sound', N, '    a->note.running = false;\n    write_note(a);\n    if (!heard) {', '    if (!heard) {'),
 ('announce: a payment does not clear the repeat', N, '    a->has_repeat = false;\n    a->has_signal = false;\n    if (a->count', '    if (a->count'),
 ('announce: a repeat gets the success tone', N, 'return what->repeat || what->test ? SB_SOUND_NOTICE : SB_SOUND_PAID;', 'return what->test ? SB_SOUND_NOTICE : SB_SOUND_PAID;'),

 ('json: duplicate keys accepted', J, 'if (p == NULL || !key_is_new(start[depth - 1u], key, end)) {', 'if (p == NULL || (!key_is_new(start[depth - 1u], key, end) && depth > 100u)) {'),
 ('json: depth limit off by one', J, 'if (depth >= SB_JSON_MAX_DEPTH) {', 'if (depth > SB_JSON_MAX_DEPTH) {'),
 ('json: control characters in strings accepted', J, '    if (c < 0x20u) {', '    if (c < 0x10u) {'),

 ('amount: third decimal accepted', A, '        if (a->frac_digits >= 2u) {', '        if (a->frac_digits >= 3u) {'),
 ('amount: maximum + 1 paisa accepted', A, '    if (v > a->max) {\n        return SB_AMOUNT_TOO_HIGH;', '    if (v > a->max + 1u) {\n        return SB_AMOUNT_TOO_HIGH;'),
 ('amount: minimum - 1 paisa accepted', A, '    if (v < a->min) {', '    if (v + 1u < a->min) {'),
 ('link: time not noted on tick', L, '    note_time(l, now);\n    if (l->store_again_at', '    if (l->store_again_at'),
 ('link: ready timeout never fires', L, '            link_down(l, SB_LINK_DOWN_NO_READY, SB_LINK_CLOSE_NORMAL, now);\n            return;', '            return;'),
 ('link: the stored number is one too low', L, '    l->handled_msg = l->waiting[done - 1u].msg;', '    l->handled_msg = l->waiting[done - 1u].msg - 1u;'),
 ('link: stop leaves the key', L, '    open = l->state >= SB_LINK_CONNECTING;\n    wipe_session(l);', '    open = l->state >= SB_LINK_CONNECTING;'),
 ('link: has_last_msg ignored at init', L, 'l->has_handled = cfg->has_last_msg;', 'l->has_handled = false;'),
 ('link: back-off never grows', L, '    if (l->backoff_step + 1u < BACKOFF_STEPS) {\n        l->backoff_step++;\n    }', ''),
 ('link: challenge ns of 30 hex accepted', L, 'if (!f_hex(obj, "ns", ns_hex, 2u * SB_LINK_NONCE_LEN)) {', 'if (!f_hex(obj, "ns", ns_hex, 2u * SB_LINK_NONCE_LEN) && !f_hex(obj, "ns", ns_hex, 30u)) {'),
 ('link: sale id of 41 characters accepted', L, 'return f_str(obj, "sale", out, SB_LINK_SALE_ID_SIZE, SB_LINK_SALE_ID_CHARS,', 'return f_str(obj, "sale", out, SB_LINK_SALE_ID_SIZE, SB_LINK_SALE_ID_CHARS + 1u,'),
 ('link: cfg min above max accepted', L, '        m->u.ready.cfg.min > m->u.ready.cfg.max || ', '        '),
 ('link: ota url without https accepted', L, 'url_len < 9u || memcmp(m->u.ota_offer.url, "https://", 8) != 0 ||', 'url_len < 9u ||'),
 ('announce: a payment played before the settings are known', N, ' || (message && !a->known)) {', ') {'),
 ('announce: settings not given to what waits', N, '        a->waiting[i].test = test;\n', '        a->waiting[i].test = test && a->known;\n'),
 ('sale: the short notice covers the one that asks for a key', S, 'if (s->notice != SB_SALE_SAY_NONE && s->notice_msg == what->msg) {', 'if (s->notice != SB_SALE_SAY_NONE && s->notice_msg == what->msg && now == 0u) {'),
 ('sale: a repeat keeps the mark from before ready', S, '    again.test = s->test;\n', ''),
 ('sale: PAID from sale.closed', S, '    enter_closed(s, end_of(m->u.sale_closed.reason), now);', '    enter_closed(s, end_of(m->u.sale_closed.reason), now);\n    s->state = SB_SALE_PAID;'),
 ('sale: paid while idle changes the screen to PAID', S, '(s->state == SB_SALE_REQUESTING || s->state == SB_SALE_SHOWING ||', '(s->state == SB_SALE_IDLE || s->state == SB_SALE_REQUESTING || s->state == SB_SALE_SHOWING ||'),
 ('sale: amount line kept after a paid sale', S, '        s->state = SB_SALE_PAID;\n        sb_amount_reset(&s->entry);', '        s->state = SB_SALE_PAID;'),
 ('sale: cancel sent twice on one connection', S, '    if (s->online && s->cancel_wanted && !s->cancel_sent && s->sale_id', '    if (s->online && s->cancel_wanted && s->sale_id'),
 ('sale: cfg limits not applied', S, '    (void)sb_amount_set_limits(&s->entry, m->u.ready.cfg.min, m->u.ready.cfg.max);\n', ''),
 ('sale: language not taken from cfg', S, '    s->lang = m->u.ready.cfg.lang;\n', ''),
 ('sale: restart sale not shown', S, '            accept_qr(s, open, now);\n        }\n        break;\n    case SB_SALE_REQUESTING:', '        }\n        break;\n    case SB_SALE_REQUESTING:'),
 ('sale: notice never cleared', S, '    if (s->notice != SB_SALE_SAY_NONE && now >= s->notice_until) {', '    if (s->notice != SB_SALE_SAY_NONE && now >= s->notice_until && now == 0u) {'),
 ('sale: abandoned request not cancelled', S, 'if (streq(open->ref, s->abandoned_ref) || !sb_amount_is_empty(&s->entry)) {', 'if (!sb_amount_is_empty(&s->entry)) {'),
]

def run(cmd, timeout):
    try:
        r = subprocess.run(cmd, shell=True, cwd=MIR + '/firmware/host_tests', capture_output=True, text=True, errors='replace', timeout=timeout)
        return r.returncode, (r.stdout + r.stderr)
    except subprocess.TimeoutExpired:
        return 124, 'TIMEOUT'

def fresh():
    if os.path.exists(MIR):
        shutil.rmtree(MIR)
    os.makedirs(MIR + '/docs')
    shutil.copy(SRC + '/docs/protocol-vectors.json', MIR + '/docs/')
    shutil.copytree(SRC + '/firmware', MIR + '/firmware', ignore=shutil.ignore_patterns('build', '.venv', '__pycache__'))

TESTS = os.environ.get('MUT_TESTS', 'test_amount test_json test_link test_sale test_announce test_fuzz')
CMD = ('SB_FUZZ_ITERS=40000 make -j6 test-plain BUILD=build/m COMPONENTS="common amount link sale voice sound announce" '
       'TESTS="%s" TOOLS=""' % TESTS)

only = sys.argv[1:]
fresh()
rc, out = run(CMD, 600)
if rc != 0:
    print('BASELINE FAILS'); print(out[-3000:]); sys.exit(1)
print('baseline passes')
caught = missed = 0
for name, path, old, new in M:
    if only and not any(o in name for o in only):
        continue
    full = MIR + '/' + path
    text = open(full).read()
    if text.count(old) != 1:
        print('SKIP  (anchor found %d times) %s' % (text.count(old), name)); missed += 1
        continue
    open(full, 'w').write(text.replace(old, new))
    time.sleep(0.01)
    rc, out = run(CMD, 240)
    open(full, 'w').write(text)
    os.utime(full)
    if rc == 0:
        print('MISSED          %s' % name); missed += 1
    else:
        why = 'timeout' if rc == 124 else ('compile' if 'error:' in out and 'FAIL' not in out else 'test')
        firsts = [l for l in out.splitlines() if l.startswith('FAIL') or 'error:' in l or 'FAILED' in l or 'violation' in l][:1]
        print('caught (%s) %s   <- %s' % (why, name, (firsts[0][:110] if firsts else ''))); caught += 1
print('caught %d, not caught %d' % (caught, missed))
