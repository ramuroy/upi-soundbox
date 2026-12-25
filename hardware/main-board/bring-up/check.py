#!/usr/bin/env python3
"""check.py - prove the bring-up procedures against the design files.

  python3 check.py            check; ends with an error code if anything is wrong
  python3 check.py --faults   put faults in on purpose (in memory only) and show
                              that the check finds each one

What is checked:
  1. Every part and test pad named in the .md files and in test-record.csv is in
     the netlist. Where a net is named with it, as in "TP3 (3V3)", it sits on it.
  2. Every limit in test-record.csv follows from its "source" column.
  3. The limits, units and pads printed in the .md tables are those of the record,
     and every row of the record is used by a procedure, and the other way round.
  4. The key table is the one of the schematic and of the firmware.
  5. The commands and options in the procedures exist in this repository's scripts.

How to write a source. Several are joined with " ;; ". Each names the limit it
proves (low, high, both) or only gives background (info):
  both=budget: TEXT       the line of budget-output.txt with TEXT holds the number
  both=arch: TEXT         the same for ../design/architecture.md
  low=file: PATH | TEXT   the same for any file of the repository
  high=calc: EXPRESSION   the number follows from part values: R4, C1, par(a, b)
  high=sheet: FILE p.N    a page of a datasheet that a manifest lists (the number
                          itself is NOT read from the PDF)
  low=own: REASON         our own choice, with the reason
Python standard library only.
"""
import ast
import csv
import io
import operator
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOARD = HERE.parent
REPO = BOARD.parent.parent


def read(path):
    return Path(path).read_text(encoding="utf-8")


BOM = read(BOARD / "schematic/output/bom.csv")
DOCS = ("README.md", "assembly.md", "first-power.md", "functional-test.md", "stress-test.md")
RECORD = "test-record.csv"
COLUMNS = ["id", "what", "where", "expected", "low limit", "high limit", "unit", "source"]

REF = r"(?:TP|SW|DS|LS|[RCUJLQD])\d+"
WITH_NET = re.compile(rf"(?<![\w-])({REF})(?:\.([A-Z]*\d+|SH|MP))?`?\s*\(`?([A-Z0-9][A-Z0-9_]+)`?\)")
BARE = re.compile(rf"(?<![\w.-])({REF})(?:\.([A-Z]*\d+|SH|MP))?(?![\w-])")
NETLIKE = re.compile(r"(?<![\w/])((?:CC\d|CHIP|EFUSE|LCD|KEY|SW|BL|I2S|AMP|USB|VBUS|BUCK|LED|SPK|"
                     r"SUPERVISOR|PWR)_[A-Z][A-Z0-9_]*)(?!\w)")
NUMBER = re.compile(r"(?<![\w.])-?\d+(?:\.\d+)?")
ROW_ID = re.compile(r"\b[A-Z]{2,3}\d?-\d{2}\b")


# ---- the netlist ---------------------------------------------------------
class Netlist:
    def __init__(self, text, bom):
        parts, nets = text.split("(nets", 1)
        self.value = dict(re.findall(r'\(comp\s*\(ref "([^"]+)"\)\s*\(value "([^"]*)"\)', parts))
        # Display and speaker hang on cables: they are in the parts list only.
        for row in csv.DictReader(io.StringIO(bom)):
            if row["Footprint"] == "off the board" and re.fullmatch(REF, row["References"]):
                self.value.setdefault(row["References"], row["Part number"])
        self.pin_net = {}
        for block in re.split(r"\(net\s", nets)[1:]:
            name = re.search(r'\(name "([^"]*)"\)', block).group(1).split("/")[-1]
            for ref, pin in re.findall(r'\(ref "([^"]+)"\)\s*\(pin "([^"]+)"\)', block):
                self.pin_net[ref, pin] = name
        self.nets = {n for n in self.pin_net.values() if not n.startswith("unconnected")}
        self.pads = {r: n for (r, _), n in self.pin_net.items() if r.startswith("TP")}

    def nets_of(self, ref):
        return {n for (r, _), n in self.pin_net.items() if r == ref}

    def number(self, ref):
        """Value of a resistor or capacitor in ohm or farad."""
        m = re.match(r"([\d.]+)\s*([kMµnp]?)", self.value[ref])
        return float(m[1]) * {"": 1, "k": 1e3, "M": 1e6, "µ": 1e-6, "n": 1e-9, "p": 1e-12}[m[2]]


# ---- arithmetic for "calc" -----------------------------------------------
OPS = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul, ast.Div: operator.truediv}


def calc(text, net):
    def go(n):
        if isinstance(n, ast.Constant) and isinstance(n.value, (int, float)):
            return n.value
        if isinstance(n, ast.BinOp) and type(n.op) in OPS:
            return OPS[type(n.op)](go(n.left), go(n.right))
        if isinstance(n, ast.Name) and n.id in net.value:
            return net.number(n.id)
        if isinstance(n, ast.Call) and getattr(n.func, "id", "") == "par" and n.args:
            return 1 / sum(1 / go(a) for a in n.args)
        raise ValueError(f"not allowed in a calculation: {ast.dump(n)[:60]}")
    return go(ast.parse(text, mode="eval").body)


def rounds_to(value, limit_text):
    """Is limit_text the value, rounded to the digits it shows?"""
    digits = len(limit_text.partition(".")[2])
    return abs(value - float(limit_text)) <= 0.5 * 10 ** -digits + 1e-9


# ---- the check -----------------------------------------------------------
class Check:
    def __init__(self, texts, netlist):
        self.t, self.net = texts, netlist
        self.bad, self.count = [], 0
        self.budget = read(BOARD / "design/budget/budget-output.txt")
        self.arch = read(BOARD / "design/architecture.md")
        self.manifests = "".join(read(p) for p in sorted((BOARD / "datasheets").glob("manifest*.md")))

    def want(self, ok, where, text):
        self.count += 1
        if not ok:
            self.bad.append(f"{where}: {text}")

    def run(self):
        self.rows = list(csv.DictReader(io.StringIO(self.t[RECORD])))
        for name in (*DOCS, RECORD):
            self.names(name)
        self.record()
        self.tables()
        self.pads()
        self.keys()
        for name in DOCS:
            self.commands(name)
        return self.bad

    # 1. parts, pads, nets
    def names(self, name):
        for no, line in enumerate(self.t[name].splitlines(), 1):
            at = f"{name}:{no}"
            for ref, pin, net in WITH_NET.findall(line):
                if ref not in self.net.value:
                    continue  # reported below
                if net not in self.net.nets:
                    part_name = net in self.net.value[ref]
                    self.want(part_name and not ref.startswith("TP"), at, f"{ref} ({net}): no such net")
                elif pin:
                    real = self.net.pin_net.get((ref, pin))
                    self.want(real == net, at, f"{ref}.{pin} is on {real}, not on {net}")
                else:
                    real = self.net.nets_of(ref)
                    self.want(net in real, at, f"{ref} is on {', '.join(sorted(real))}, not on {net}")
            for ref, pin in BARE.findall(line):
                self.want(ref in self.net.value, at, f"{ref} is not in the netlist")
                if pin and ref in self.net.value:
                    self.want((ref, pin) in self.net.pin_net, at, f"{ref} has no pin {pin} with a net")
            for net in NETLIKE.findall(line):
                self.want(net in self.net.nets, at, f"{net} is not a net of the netlist")

    # 2. the record
    def record(self):
        head = next(csv.reader(io.StringIO(self.t[RECORD])))
        self.want(head[:len(COLUMNS)] == COLUMNS, RECORD, "the first columns are not " + ", ".join(COLUMNS))
        self.want(len(head) > len(COLUMNS), RECORD, "no empty columns for the result")
        seen = set()
        for r in self.rows:
            i = r["id"]
            self.want(ROW_ID.fullmatch(i) and i not in seen, RECORD, f"id {i!r} is wrong or used twice")
            seen.add(i)
            self.want(None not in r and None not in r.values(), RECORD, f"{i}: wrong number of columns")
            self.want(all(r[k] for k in ("what", "where", "expected", "unit", "source")), RECORD, f"{i}: empty cell")
            self.want(not any(v for k, v in r.items() if k not in COLUMNS), RECORD, f"{i}: the record is not blank")
            for ref in re.findall(r"\bTP\d+\b", r["where"]):
                self.want(re.search(rf"\b{ref} \(", r["where"]), RECORD, f"{i}: {ref} without its net")
            open_limits = {k for k in ("low", "high") if r[f"{k} limit"]}
            self.want(open_limits or r["unit"] in ("yes/no", "note"), RECORD, f"{i}: no limit")
            for item in r["source"].split(" ;; "):
                m = re.match(r"(low|high|both|info)=(budget|arch|file|calc|sheet|own): (.+)", item)
                self.want(m, RECORD, f"{i}: cannot read the source {item!r}")
                if not m:
                    continue
                for which in {"both": ("low", "high"), "info": ()}.get(m[1], (m[1],)):
                    limit = r[f"{which} limit"]
                    self.want(limit, RECORD, f"{i}: a source for a {which} limit that is not there")
                    if limit:
                        self.proof(i, which, limit, m[2], m[3])
                        open_limits.discard(which)
                if m[1] == "info":
                    self.proof(i, None, None, m[2], m[3])
            self.want(not open_limits, RECORD, f"{i}: no source for the limit: {', '.join(sorted(open_limits))}")

    def proof(self, i, which, limit, kind, text):
        if kind == "own":
            self.want(len(text) > 10, RECORD, f"{i}: give a reason")
        elif kind == "calc":
            try:
                value = calc(text, self.net)
            except (ValueError, SyntaxError, KeyError, ZeroDivisionError) as e:
                self.want(False, RECORD, f"{i}: cannot calculate {text!r}: {e}")
                return
            self.want(limit is None or rounds_to(value, limit), RECORD,
                      f"{i}: {which} limit {limit}, but {text} = {value:.4f}")
        elif kind == "sheet":
            m = re.match(r"(\S+\.pdf) p\.\d+", text)
            self.want(m and (m[1] in self.manifests or (BOARD / "datasheets" / m[1]).is_file()), RECORD,
                      f"{i}: no datasheet and page in {text!r}")
        else:
            if kind == "file":
                path, _, text = text.partition(" | ")
                if not (REPO / path).is_file():
                    self.want(False, RECORD, f"{i}: {path} does not exist")
                    return
                body = read(REPO / path)
            else:
                body = self.budget if kind == "budget" else self.arch
            lines = [ln for ln in body.splitlines() if text in ln]
            self.want(lines, RECORD, f"{i}: {text!r} is not in the {kind}")
            if lines and limit is not None:
                found = {float(n) for ln in lines for n in re.findall(r"\d+(?:\.\d+)?", ln)}
                self.want(float(limit) in found, RECORD,
                          f"{i}: {which} limit {limit} is not in the {kind} line {lines[0].strip()[:90]!r}")

    # 3. the tables of the procedures against the record
    def tables(self):
        rows = {r["id"]: r for r in self.rows}
        used = set()
        for name in DOCS:
            head = []
            for no, line in enumerate(self.t[name].splitlines(), 1):
                at = f"{name}:{no}"
                for i in ROW_ID.findall(line):
                    self.want(i in rows, at, f"{i} is not in the record")
                    used.add(i)
                if not line.startswith("|"):
                    head = []
                    continue
                cells = [c.strip() for c in line.strip().strip("|").split("|")]
                head = head or cells
                r = rows.get(cells[0])
                if not r or "Limits" not in head:
                    continue
                self.want(len(cells) == len(head), at, f"{cells[0]}: wrong number of cells")
                cell = dict(zip(head, cells))
                want = [r[k] for k in ("low limit", "high limit") if r[k]]
                got = NUMBER.findall(cell["Limits"])
                self.want([float(x) for x in got] == [float(x) for x in want], at,
                          f"{cells[0]}: limits {cell['Limits']!r}, the record has {want}")
                self.want(not want or r["unit"] in cell["Limits"], at, f"{cells[0]}: the unit is {r['unit']}")
                if "Where" in cell:
                    # ground pads may be left out in the text
                    pads = [{p for p in re.findall(r"\bTP\d+\b", x) if self.net.pads.get(p) != "GND"}
                            for x in (cell["Where"], r["where"])]
                    self.want(pads[0] == pads[1], at, f"{cells[0]}: other pads than in the record")
        for i in rows:
            self.want(i in used, RECORD, f"{i} is not used in any procedure")

    # every pad is measured; the list of nets without a pad is right
    def pads(self):
        for ref, net in sorted(self.net.pads.items()):
            self.want(re.search(rf"\b{ref} \({net}\)", self.t[RECORD]), RECORD, f"{ref} ({net}) is never measured")
        m = re.search(r"^Nets without a test pad: (.+?)\n\n", self.t["README.md"], re.S | re.M)
        listed = set(re.findall(r"`(\w+)`", m[1])) if m else set()
        real = self.net.nets - set(self.net.pads.values())
        self.want(listed == real, "README.md", f"nets without a pad: differs in {sorted(listed ^ real)}")

    # 4. the key table
    def keys(self):
        src = read(REPO / "firmware/components/keypad/src/sb_keypad.c")
        keymap = re.findall(r"SB_KEY_(\w+)", re.search(r"KEY_MAP\[.*?=\s*\{(.*?)\n\};", src, re.S)[1])
        found = re.findall(r"^\| [A-Z]{3}-\d\d \| (SW\d+) \| (.+?) \| .*?(TP\d+) \(KEY_ROW(\d)\).*?(TP\d+) \(KEY_COL(\d)\)",
                           self.t["functional-test.md"], re.M)
        self.want(len(found) == 16, "functional-test.md", f"{len(found)} keys in the key table, not 16")
        names = {".": "DOT"}
        for sw, key, _, row, _, col in found:
            nets = [self.net.pin_net.get((sw, p)) for p in "1234"]
            self.want(nets == [f"SW_ROW{row}"] * 2 + [f"SW_COL{col}"] * 2, "functional-test.md",
                      f"{sw} is not in row {row}, column {col}")
            want = keymap[int(row) * 4 + int(col)]
            self.want(names.get(key, key.upper()) == want, "functional-test.md", f"{sw}: the firmware says {want}")

    # 5. commands
    def command(self, tree, name, options, at):
        known, required = tree.get(name, (set(), set()))
        self.want(name in tree, at, f"no command {name!r}")
        self.want(options <= known, at, f"no such option: {', '.join(sorted(options - known))}")
        self.want(required <= options, at, f"missing: {', '.join(sorted(required - options))}")

    def commands(self, name):
        fw, be = REPO / "firmware", REPO / "backend"
        cli = command_tree(read(be / "src/soundbox/cli.py"))
        builds = re.search(r"^case .*?esac", read(fw / "build.sh"), re.S | re.M)[0]
        partitions = read(fw / "partitions.csv").lower()
        esptool = {"chip-id", "flash-id", "read-mac", "write-flash", "erase-flash"}  # esptool v5.7.0
        others = {"git", "cp", "cd", "cat", "mkdir", "ncat", "sha256sum", "stat", "uv", "mv", "ls", "printf", "ping"}
        for block in re.findall(r"```sh\n(.*?)```", self.t[name], re.S):
            for line in block.replace("\\\n", " ").splitlines():
                line = re.sub(r"\s+#.*", "", line).strip()
                if not line or line.startswith("#"):
                    continue
                words = line.removeprefix("sudo ").split()
                at = f"{name}: {line[:70]}"
                options = {w.split("=")[0] for w in words if w.startswith("--")}
                if words[0] == "./build.sh":
                    self.want(re.search(rf"\b{re.escape(words[1])}\b", builds), at, "no such build")
                elif words[0] == "python3" and words[1].endswith(".py"):
                    ok = (fw / words[1]).is_file()
                    self.want(ok, at, "no such script in firmware/")
                    self.command(command_tree(read(fw / words[1]) if ok else ""), words[2], options, at)
                elif words[:2] == ["python3", "-c"]:
                    text = read(fw / "qemu/run.py")
                    self.want(all(f"def {f}(" in text for f in re.findall(r"run\.(\w+)\(", line)), at, "no such function")
                elif words[:3] == ["uv", "run", "soundboxctl"]:
                    self.command(cli, " ".join(words[3:5]), options, at)
                elif words[:2] == ["uv", "run"]:
                    self.want(f"{words[2]} = " in read(be / "pyproject.toml"), at, "no such program")
                elif words[0] == "esptool":
                    self.want(esptool & set(words), at, "no such esptool command")
                    for address in re.findall(r"\b0x[0-9a-f]+", line):
                        self.want(address in partitions, at, f"no partition at {address}")
                elif words[0] == "curl":
                    path = re.search(r"https?://[\d.]+:\d+(/[\w/]+)", line)
                    where = "".join(read(p) for p in (be / "src/soundbox").glob("*.py"))
                    self.want(path and f'"{path[1]}"' in where, at, "no such address in the backend")
                else:
                    self.want(words[0] in others or words[:3] == ["python3", "-m", "http.server"], at,
                              "a command this check does not know")


def command_tree(text):
    """{"group command" or "command": (options, required options)} of an argparse program, read as text."""
    tree, group, now = {}, "", []
    for line in text.splitlines():
        if m := re.search(r'add_parser\("([\w-]+)".*\.add_subparsers\(', line):
            group, now = m[1] + " ", []
        elif m := re.search(r'\badd_parser\("([\w-]+)"', line):
            group, now = "", [m[1]]
        elif m := re.search(r'\b_add\(\w+, "([\w-]+)"', line):
            now = [group + m[1]]
        elif re.search(r"\bfor name, \w+ in \(", line):
            now = [group + n for n in re.findall(r'\("(\w+)"', line)]
        for name in now:
            options, required = tree.setdefault(name, (set(), set()))
            if m := re.search(r'add_argument\("(--[\w-]+)"', line):
                options.add(m[1])
                if "required=True" in line:
                    required.add(m[1])
    return tree


# ---- faults on purpose ---------------------------------------------------
def faults(texts, net):
    def edit(name, old, new):
        assert old in texts[name], f"{old!r} is not in {name}: change the fault list"
        return {**texts, name: texts[name].replace(old, new, 1)}

    cases = [
        ("a pad on the wrong net", edit("first-power.md", "TP3 (3V3)", "TP3 (5V0)")),
        ("a pad that does not exist", edit("first-power.md", "TP3 (3V3)", "TP43 (3V3)")),
        ("a pin on the wrong net", edit(RECORD, "J3.1 (SPK_P)", "J3.2 (SPK_P)")),
        ("a net that does not exist", edit("README.md", "`BUCK_SW`", "`BUCK_SWITCH`")),
        ("a limit that is not in the budget", edit(RECORD, ",5.592,5.878,", ",5.592,5.900,")),
        ("a calculated limit that is wrong", edit(RECORD, ",4.82,5.12,", ",4.72,5.12,")),
        ("a limit without a source", edit(RECORD, "both=budget: nominal", "info=budget: nominal")),
        ("a table that differs from the record", edit("first-power.md", "5.592 to 5.878 V", "5.592 to 5.978 V")),
        ("a row the record does not have", edit("stress-test.md", "ST7-04", "ST7-94")),
        ("two keys exchanged", edit("functional-test.md", "| SW4 | Clear |", "| SW4 | Cancel |")),
        ("an option that does not exist", edit("first-power.md", "--key-file", "--keyfile")),
        ("a command that does not exist, behind sudo", edit("stress-test.md", "sudo ping -f", "sudo pingg -f")),
        ("a backend command that does not exist", edit("functional-test.md", "soundboxctl sale list", "soundboxctl sale show")),
        ("an option of another command", edit("stress-test.md", "--ttl 3600", "--limit 3600")),
        ("an option that is missing", edit("first-power.md", " --host HOST", "")),
        ("a wrong flash address", edit("first-power.md", "0x630000", "0x640000")),
        ("a result left in the blank record", edit(RECORD, ",,,,,\n", ",3.2,,,,\n")),
    ]
    missed = 0
    for what, changed in cases:
        found = Check(changed, net).run()
        missed += not found
        print(f"{'found ' if found else 'MISSED'}  {what}" + (f": {found[0]}" if found else ""))
    netlist = read(BOARD / "schematic/output/soundbox-main.net")
    changed = netlist.replace('(value "499 kΩ', '(value "470 kΩ', 1)
    assert changed != netlist, "R4 is not 499 kΩ any more: change the fault list"
    found = Check(texts, Netlist(changed, BOM)).run()
    missed += not found
    print(f"{'found ' if found else 'MISSED'}  another value of R4 in the schematic" + (f": {found[0]}" if found else ""))
    print(f"{len(cases) + 1} faults, {missed} missed")
    return missed


def main():
    texts = {n: read(HERE / n) for n in (*DOCS, RECORD)}
    net = Netlist(read(BOARD / "schematic/output/soundbox-main.net"), BOM)
    check = Check(texts, net)
    bad = check.run()
    for line in bad:
        print("WRONG ", line)
    print(f"{check.count} checks, {len(bad)} failed. {len(check.rows)} rows in the record, "
          f"{len(net.pads)} test pads, {len(net.nets)} nets.")
    if "--faults" in sys.argv[1:] and not bad:
        return 1 if faults(texts, net) else 0
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
