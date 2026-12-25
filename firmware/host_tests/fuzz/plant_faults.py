#!/usr/bin/env python3
"""plant_faults.py - does the fuzzer find faults that are known to be there?

Makes a copy of firmware/ and docs/protocol-vectors.json, puts one fault at a
time into it, builds the fuzzer against it and measures how long it takes until
the fault is found. The input that found it is made smaller, and must pass in
the program without the fault: that shows that the fault is what was found.

The project tree is never changed. Name part of a fault to run only that one:

  python3 plant_faults.py --tree ../.. --work build/plant --san-libdir "" "tag check"
"""

import argparse
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

LINK = 'components/link/src/sb_link.c'
JSON = 'components/link/src/sb_json.c'
SALE = 'components/sale/src/sb_sale.c'
AMOUNT = 'components/amount/src/sb_amount.c'
PACK = 'components/voice/src/sb_voicepack.c'
WSMSG = 'components/wsmsg/src/sb_wsmsg.c'
KEYPAD = 'components/keypad/src/sb_keypad.c'
UPDATE = 'components/update/src/sb_update.c'
QR = 'components/qrlayout/src/sb_qr.c'
UI = 'components/ui/src/sb_ui.c'

# name, target, file, old text (exactly once in the file), new text
FAULTS = [
    # --- the five kinds the task names ---
    ('off by one: a string may fill its buffer, the NUL goes behind it', 'json', JSON,
     '        if (k >= cap - n) {', '        if (k > cap - n) {'),
    ('length check missing: a frame shorter than its tag is accepted', 'link', LINK,
     'if (data == NULL || len < SB_LINK_MIN_FRAME || len > SB_LINK_MAX_FRAME) {',
     'if (data == NULL || len > SB_LINK_MAX_FRAME) {'),
    ('tag check skipped', 'link', LINK,
     '    if (!match) {\n        l->stat_frames_bad++;',
     '    if (!match && l->rx_seq > 1000000u) {\n        l->stat_frames_bad++;'),
    ('wrong transition: a QR with no seconds left goes to Paid', 'sale', SALE,
     's->state = q->ttl_s > 0u ? SB_SALE_SHOWING : SB_SALE_CHECKING;',
     's->state = q->ttl_s > 0u ? SB_SALE_SHOWING : SB_SALE_PAID;'),
    ('signed overflow: paise counted in an int', 'amount', AMOUNT,
     '    sb_paise_t paise = (sb_paise_t)rupees * 100u;',
     '    sb_paise_t paise = (sb_paise_t)((int)rupees * 100);'),
    # --- more, one or two for each target ---
    ('only 31 of the 32 tag bytes are compared', 'link', LINK,
     '    for (i = 0; i < n; i++) {\n        diff =', '    for (i = 0; i + 1u < n; i++) {\n        diff ='),
    ('frames from the server are not counted (replay)', 'link', LINK,
     '    l->rx_seq++;\n    l->stat_frames_ok++;', '    l->stat_frames_ok++;'),
    ('the session key stays in memory after the link is down', 'link', LINK,
     '    sb_link_wipe(l->k_s, sizeof l->k_s);\n', ''),
    ('a message with the stored number is announced again', 'sale', LINK,
     'if (l->has_handled && msg <= l->handled_msg) {',
     'if (l->has_handled && msg < l->handled_msg) {'),
    ('acknowledged although the number could not be stored', 'sale', LINK,
     '    if (!try_store(l)) {\n        return; /* no ack',
     '    if (!try_store(l)) {\n        (void)send_ack(l, msg, now);\n        return; /* no ack'),
    ('paid for another sale is taken for the sale on the screen', 'link', SALE,
     "    if (on_screen && s->sale_id[0] != '\\0' && !streq(m->u.sale_paid.sale, s->sale_id)) {",
     '    if (on_screen && s->sale_id[0] == 35) {'),
    ('the QR of a wrong amount is shown', 'link', SALE,
     '    if (q->amount != s->amount) {', '    if (q->amount != s->amount && s->amount == 0u) {'),
    ('voice pack: the length of a clip is not checked against the data', 'pack', PACK,
     'if (offset != expect || length > data_length - expect) {', 'if (offset != expect) {'),
    ('voice pack: the total size is not checked against the partition', 'pack', PACK,
     '(uint64_t)total != want_total || want_total > (uint64_t)cap', '(uint64_t)total != want_total'),
    ('WebSocket parts: one byte too many fits into the buffer', 'wsmsg', WSMSG,
     '    room = sizeof w->buf - w->len;', '    room = sizeof w->buf - w->len + 1u;'),
    ('keypad: phantom keys are not blocked', 'keypad', KEYPAD,
     '        if (r != row && (row_seen(kp, r) & bit) != 0u) {\n            return false;',
     '        if (r != row && (row_seen(kp, r) & bit) != 0u) {\n            return true;'),
    ('update: an offer larger than the slot is taken', 'update', UPDATE,
     ' size == 0u ||\n        size > u->slot_size) {', ' size == 0u) {'),
    ('QR: strip one row below the screen', 'qr', QR,
     'if (rows == 0 || (unsigned)y + (unsigned)rows > SB_QR_SCREEN_H) {',
     'if (rows == 0 || (unsigned)y + (unsigned)rows > SB_QR_SCREEN_H + 1u) {'),
    ('screen: a line of text runs over the right edge', 'screen', UI,
     '    while (at < len && x + f->width <= SB_UI_COLS) {', '    while (at < len) {'),
]  # fmt: skip


class Bench:
    def __init__(self, args):
        self.args = args
        self.here = Path(__file__).resolve().parent
        self.work = Path(args.work).resolve()
        self.tree = self.work / 'firmware'
        self.found = self.work / 'found'

    def copy(self):
        """A fresh copy of what the Makefile needs."""
        source = Path(self.args.tree).resolve()
        if self.tree.exists():
            shutil.rmtree(self.tree)
        skip = shutil.ignore_patterns('build', '.venv', '__pycache__', 'managed_components')
        for part in ('components', 'tools', 'host_tests'):
            shutil.copytree(source / part, self.tree / part, ignore=skip)
        (self.work / 'docs').mkdir(parents=True, exist_ok=True)
        shutil.copy(source.parent / 'docs' / 'protocol-vectors.json', self.work / 'docs')
        self.found.mkdir(exist_ok=True)

    def build(self, name):
        """Build work/<name>/fuzz. Returns the compiler's output if it fails."""
        out = self.work / name
        cmd = ['nice', '-n', '10', 'make', '-s', '-C', str(self.here), f'TREE={self.tree}',
               f'BUILD={out}', f'SAN_LIBDIR={self.args.san_libdir}', str(out / 'fuzz')]  # fmt: skip
        r = subprocess.run(cmd, capture_output=True, text=True, check=False)
        return None if r.returncode == 0 else r.stdout + r.stderr

    def fuzz(self, name, *options):
        cmd = ['nice', '-n', '10', str(self.work / name / 'fuzz'), *options]
        for known in self.args.known:
            cmd += ['-k', known]
        r = subprocess.run(cmd, capture_output=True, text=True, errors='replace', check=False)
        return r.returncode, r.stdout + r.stderr


def reason(out):
    """The line that says what was wrong."""
    for line in out.splitlines():
        if re.match(r'fuzz\w*\.c:\d+: ', line):
            return line
        m = re.search(r'(ERROR: AddressSanitizer: \S+|[\w./]+:\d+:\d+: runtime error: .*)', line)
        if m:
            place = re.search(r' in (sb_\w+|\w+) \S*?/(\w+\.c:\d+)', out)
            where = f' ({place[1]}, {place[2]})' if place and 'Address' in m[1] else ''
            return m[1].split('components/')[-1] + where
        if line.startswith('HANG'):
            return line
    return 'unknown'


def one(bench, name, target, path, old, new):
    file = bench.tree / path
    good = file.read_text()
    if good.count(old) != 1:
        print(f'SKIPPED   {name}: the text to change is there {good.count(old)} times')
        return False
    file.write_text(good.replace(old, new))
    try:
        errors = bench.build('faulty')
    finally:
        file.write_text(good)
    if errors:
        print(f'SKIPPED   {name}: does not build\n{errors[-1500:]}')
        return False
    start = time.monotonic()
    code, out = bench.fuzz('faulty', '-t', target, '-s', str(bench.args.seed), '-T',
                           str(bench.args.seconds), '-o', str(bench.found))  # fmt: skip
    took = time.monotonic() - start
    if code == 0:
        print(f'NOT FOUND {name}: target {target}, {took:.1f} s\n          {out.splitlines()[-1]}')
        return False
    case = re.search(r'^FAILED target \S+ seed \d+ case (\d+)', out, re.M)
    if not case:
        print(f'STRANGE   {name}: exit code {code}\n{out[-1500:]}')
        return False
    file_in = bench.found / f'failed-{target}.bin'
    _, small = bench.fuzz('faulty', '-t', target, '-m', '-f', str(file_in))
    replay = small.strip().splitlines()[-1]
    if not re.fullmatch('([0-9a-f]{2})+', replay):  # nothing is left: any input fails
        replay = '00'
    clean, _ = bench.fuzz('good', '-t', target, '-x', replay)
    print(f'FOUND     {name}\n'
          f'          target {target}, seed {bench.args.seed}, case {case[1]}, {took:.1f} s\n'
          f'          {reason(out)}\n'
          f'          input {replay}\n'
          f'          without the fault: {"passes" if clean == 0 else "FAILS TOO"}', flush=True)  # fmt: skip
    return clean == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--tree', default='../..')
    parser.add_argument('--work', default='build/plant')
    parser.add_argument('--san-libdir', default='')
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--seconds', type=int, default=300)
    parser.add_argument('--known', default='', help='findings to pass over, with commas')
    parser.add_argument('only', nargs='*')
    args = parser.parse_args()
    args.known = [k for k in args.known.split(',') if k]

    bench = Bench(args)
    bench.copy()
    errors = bench.build('good')
    if errors:
        sys.exit(f'the tree without a fault does not build\n{errors}')
    chosen = [f for f in FAULTS if not args.only or any(o in f[0] for o in args.only)]
    found = sum(one(bench, *fault) for fault in chosen)
    print(f'{found} of {len(chosen)} planted faults found')
    return 0 if found == len(chosen) else 1


if __name__ == '__main__':
    sys.exit(main())
