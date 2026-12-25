#!/usr/bin/env python3
"""Every check of the main board schematic, in one run. Exits non-zero if any gate fails.

    python3 tools/sb_check.py                  check ../kicad and write ../output
    python3 tools/sb_check.py --no-output      check only

The checks read the finished KiCad files and the design record. They do not import the sheet generator, so a slip there
shows up here. What the record holds in tables is parsed from the tables. What it holds only in sentences is in
SENTENCES below: each row quotes the sentence, and the gate fails if the quote is no longer in the record.
Adapted from the checks of an earlier board by the same owner.
"""

from __future__ import annotations

import csv
import filecmp
import io
import json
import re
import shutil
import sys
import tempfile
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sb_connector  # noqa: E402
import sb_footprint_check  # noqa: E402
from sb_sch_lib import PROJECT_NAME, erc, export_netlist, run  # noqa: E402

HERE = Path(__file__).resolve().parent.parent
BOARD = HERE.parent
REPO = BOARD.parent.parent
GND, V33, V50, VBUS = "GND", "3V3", "5V0", "VBUS"

# The record's tables name the module side of a series part. The far side has its own name (record, end of section 3).
SIDE_NAMES = {"LCD_SCLK": "LCD_SCLK_J2", "USB_DP": "USB_DP_J1", "USB_DN": "USB_DN_J1", "AMP_SD": "AMP_SD_MODE", "CHIP_PU": "SUPERVISOR_RESET",
              **{f"KEY_ROW{i}": f"SW_ROW{i}" for i in range(4)}, **{f"KEY_COL{i}": f"SW_COL{i}" for i in range(4)}}

# Connections the record states in words. (quote, two-pin parts: ref -> its two nets, single pins: "ref.pin" -> net)
SENTENCES: list[tuple[str, dict[str, tuple[str, str]], dict[str, str]]] = [
    ("J1 A4, A9, B4, B9 → U2 IN", {}, {f"J1.{p}": VBUS for p in ("A4", "A9", "B4", "B9")}),
    ("C11 0.1 µF at U2 IN and GND", {"C11": (VBUS, GND)}, {}),
    ("VBUS → R101 ‖ R102 (2 × 2.7 Ω) → C1 4.7 µF → GND", {"R101": (VBUS, "VBUS_DAMP"), "R102": (VBUS, "VBUS_DAMP"), "C1": ("VBUS_DAMP", GND)}, {}),
    ("J1 A5 / B5 → R1 / R2 5.1 kΩ → GND; ESD in U6", {"R1": ("CC1", GND), "R2": ("CC2", GND)},
     {"J1.A5": "CC1", "J1.B5": "CC2", "U6.1": "CC1", "U6.10": "CC1", "U6.5": "CC2", "U6.6": "CC2"}),
    ("CC → 100 kΩ (R15 / R16) → GPIO1 / GPIO2; 100 kΩ (R17 / R18) and 0.1 µF (C15 / C16) to GND",
     {"R15": ("CC1", "CC1_SENSE"), "R16": ("CC2", "CC2_SENSE"), "R17": ("CC1_SENSE", GND), "R18": ("CC2_SENSE", GND),
      "C15": ("CC1_SENSE", GND), "C16": ("CC2_SENSE", GND)}, {}),
    ("J1 A6 + B6, A7 + B7 → U6 → R19 / R20 22 Ω → GPIO20 / GPIO19", {"R19": ("USB_DP_J1", "USB_DP"), "R20": ("USB_DN_J1", "USB_DN")},
     {"J1.A6": "USB_DP_J1", "J1.B6": "USB_DP_J1", "J1.A7": "USB_DN_J1", "J1.B7": "USB_DN_J1",
      "U6.2": "USB_DN_J1", "U6.9": "USB_DN_J1", "U6.4": "USB_DP_J1", "U6.7": "USB_DP_J1"}),
    ("J1 shell and A1, A12, B1, B12 → ground plane", {}, {f"J1.{p}": GND for p in ("A1", "A12", "B1", "B12", "SH")}),
    ("R4 499 kΩ from VBUS, R5 200 kΩ and C17 10 nF to GND", {"R4": (VBUS, "EFUSE_EN"), "R5": ("EFUSE_EN", GND), "C17": ("EFUSE_EN", GND)}, {}),
    ("R11 43.2 kΩ, R12 11.5 kΩ, both 0.1 %; C13 4.7 nF", {"R11": (VBUS, "EFUSE_OVLO"), "R12": ("EFUSE_OVLO", GND), "C13": ("EFUSE_OVLO", GND)}, {}),
    ("C12 4.7 nF: 5 V in 4–19 ms", {"C12": ("EFUSE_DVDT", GND)}, {}),
    ("R3 3.32 kΩ, a value TI tests", {"R3": ("EFUSE_ILM", GND)}, {}),
    ("C14 10 nF: overloads shorter than 4.0 ms pass", {"C14": ("EFUSE_ITIMER", GND)}, {}),
    ("R13 43.2 kΩ to 3V3, R14 10.0 kΩ to GND", {"R13": ("BUCK_FB", V33), "R14": ("BUCK_FB", GND)}, {}),
    ("C2 10 µF at the pin", {"C2": (V50, GND)}, {}),
    ("Output 3V3: L1 2.2 µH, C3 22 µF, C4 22 µF at the module", {"L1": ("BUCK_SW", V33), "C3": (V33, GND), "C4": (V33, GND)}, {}),
    ("U4 VDD = 3V3 with C10 0.1 µF. RESET → R39 1.02 kΩ → CHIP_PU", {"C10": (V33, GND), "R39": ("SUPERVISOR_RESET", "CHIP_PU")},
     {"U4.3": V33, "U4.1": GND, "U4.2": "SUPERVISOR_RESET"}),
    ("Power LED: 3V3 → R9 1.02 kΩ → D1 → GND", {"R9": (V33, "PWR_LED_A")}, {"D1.2": "PWR_LED_A", "D1.1": GND}),
    ("SCLK through R21 22 Ω at the module", {"R21": ("LCD_SCLK", "LCD_SCLK_J2")}, {}),
    ("R35 5.1 kΩ pulls CSX to 3V3", {"R35": ("LCD_CS", V33)}, {}),
    ("IM1 and IM2 together go to 3V3 through R37 1.02 kΩ", {"R37": ("LCD_IM1_IM2", V33)}, {}),
    ("Each cathode → 130 Ω (R61–R64) → Q1 drain. Q1 source = GND. GPIO38 → R38 1.02 kΩ → gate; R7 100 kΩ gate to GND",
     {**{f"R6{i}": (f"LED_K{i}", "BL_DRAIN") for i in range(1, 5)}, "R38": ("BL_PWM", "BL_GATE"), "R7": ("BL_GATE", GND)},
     {"Q1.1": "BL_GATE", "Q1.2": GND, "Q1.3": "BL_DRAIN"}),
    ("U5 VDD = 5V0 with C5 10 µF and C9 0.1 µF. GAIN_SLOT = GND (12 dB). Exposed pad = GND", {"C5": (V50, GND), "C9": (V50, GND)},
     {"U5.7": V50, "U5.8": V50, "U5.2": GND, "U5.17": GND, "U5.3": GND, "U5.11": GND, "U5.15": GND}),
    ("GPIO4 BCLK, GPIO5 LRCLK, GPIO6 DIN. GPIO47 → R8 5.1 kΩ → SD_MODE", {"R8": ("AMP_SD", "AMP_SD_MODE")},
     {"U5.16": "I2S_BCLK", "U5.14": "I2S_LRCLK", "U5.1": "I2S_DOUT", "U5.4": "AMP_SD_MODE"}),
    ("OUTP, OUTN → J3 → LS1. No resistor, no filter", {},
     {"U5.9": "SPK_P", "U5.10": "SPK_N", "J3.1": "SPK_P", "J3.2": "SPK_N", "LS1.1": "SPK_P", "LS1.2": "SPK_N"}),
    ("Each line: GPIO → 49.9 Ω → U7 or U8 ESD → switches",
     {**{f"R{22 + i}": (f"KEY_ROW{i}", f"SW_ROW{i}") for i in range(4)}, **{f"R{26 + i}": (f"KEY_COL{i}", f"SW_COL{i}") for i in range(4)}},
     {**{f"U7.{p}": f"SW_ROW{i}" for i, pair in enumerate(((1, 10), (2, 9), (4, 7), (5, 6))) for p in pair},
      **{f"U8.{p}": f"SW_COL{i}" for i, pair in enumerate(((1, 10), (2, 9), (4, 7), (5, 6))) for p in pair},
      **{f"SW{4 * r + c + 1}.{p}": n for r in range(4) for c in range(4) for p, n in ((1, f"SW_ROW{r}"), (2, f"SW_ROW{r}"), (3, f"SW_COL{c}"), (4, f"SW_COL{c}"))}}),
    ("R30–R33 2.2 kΩ pull each column to 3V3 on the switch side", {f"R{30 + i}": (f"SW_COL{i}", V33) for i in range(4)}, {}),
    ("Terminal 5 of every switch (frame) → GND", {}, {f"SW{i}.5": GND for i in range(1, 17)}),
    ("C4 22 µF + C6 0.1 µF at the pin", {"C6": (V33, GND)}, {}),
    ("R34 pull-up, test pad, **no capacitor**", {"R34": ("BOOT", V33)}, {}),
    ("J2's fitting nails → GND", {}, {"J2.MP": GND}),
    ("Pads 3 and 8 → GND", {}, {f"U{u}.{p}": GND for u in (6, 7, 8) for p in (3, 8)}),
    ("U6: 1 = CC1, 2 = D−, 4 = D+, 5 = CC2", {}, {"U6.1": "CC1", "U6.2": "USB_DN_J1", "U6.4": "USB_DP_J1", "U6.5": "CC2"}),
    ("Rows run through U7, columns through U8", {}, {}),
    ("Switch terminals 1 and 2 = row, 3 and 4 = column", {}, {}),
    ("Q1 pads: 1 gate, 2 source, 3 drain", {}, {}),
    ("J3 pin 1 = OUTP, pin 2 = OUTN", {}, {}),
    ("J1 A8, B8 open", {}, {}),
    ("U5 pins 5, 6, 12, 13 (N.C.) open", {}, {}),
]

# Pins the record leaves open in words, not in a table (the two sentences ending in "open" above).
OPEN_IN_WORDS = {"J1.A8", "J1.B8", "U5.5", "U5.6", "U5.12", "U5.13"}

# What each cell of the display table that is more than a plain net name means. (net, two-pin parts)
J2_CELLS = {
    "GND": (GND, {}), "GND, all 16": (GND, {}), "Open": (None, {}), "5V0": (V50, {}),
    "3V3, C7 0.1 µF": (V33, {"C7": (V33, GND)}), "3V3, C8 0.1 µF": (V33, {"C8": (V33, GND)}),
    "LCD_SCLK_J2 (the clock in SPI mode)": ("LCD_SCLK_J2", {}), "LCD_DC (data/command in SPI mode)": ("LCD_DC", {}),
    "Joined, R37 to 3V3. Never to LED-A": ("LCD_IM1_IM2", {}), "R61–R64": ("LED_K#", {}),
}
# Outputs that must stay off until the firmware runs, and the module pins that are high or pulse high before that.
# espressif-ESP32-S3-v2.2.pdf p.16-19 (tables 2-1 and 2-2 with their notes).
OFF_IN_RESET = ("AMP_SD", "BL_PWM")
HIGH_IN_RESET = {"U1.27": "GPIO0, pull-up", "U1.32": "GPIO39, pull-up until EFUSE_DIS_PAD_JTAG is burnt", "U1.36": "U0RXD, pull-up",
                 "U1.37": "U0TXD, pull-up", "U1.11": "GPIO18, high glitch at power-up", "U1.13": "GPIO19, high glitch at power-up",
                 "U1.14": "GPIO20, USB pull-up and high glitch"}
FIXTURE = ["3V3", "CHIP_PU", "BOOT", "GND", "U0RXD", "U0TXD"]    # in this order, seen from the front of the board
NC_COUNT, TP_COUNT = 19, 40


# ------------------------------------------------------------------------------------------------ readers
def sexp(text: str) -> list:
    tok = re.compile(r'\s*(?:(\()|(\))|"((?:[^"\\]|\\.)*)"|([^\s()"]+))')
    stack: list[list] = [[]]
    pos = 0
    while pos < len(text):
        m = tok.match(text, pos)
        if not m:
            break
        pos = m.end()
        if m[1]:
            stack.append([])
        elif m[2]:
            done = stack.pop()
            stack[-1].append(done)
        else:
            stack[-1].append(m[3].replace('\\"', '"') if m[3] is not None else m[4])
    return stack[0][0]


def kids(node: list, name: str) -> list[list]:
    return [c for c in node if isinstance(c, list) and c and c[0] == name]


def val(node: list, name: str) -> str:
    k = kids(node, name)
    return k[0][1] if k and len(k[0]) > 1 else ""


class Netlist:
    def __init__(self, path: Path):
        root = sexp(path.read_text(encoding="utf-8"))
        self.comps: dict[str, dict] = {}
        for c in kids(kids(root, "components")[0], "comp"):
            fields = {val(f, "name"): (f[2] if len(f) > 2 else "") for g in kids(c, "fields") for f in kids(g, "field")}
            lib = kids(c, "libsource")[0]
            flags = {val(p, "name") for p in kids(c, "property")}
            ref = val(c, "ref")
            if ref in self.comps:
                raise ValueError(f"reference {ref} used twice")
            self.comps[ref] = {"value": val(c, "value"), "footprint": val(c, "footprint"), "fields": fields, "part": val(lib, "part"),
                               "lib": val(lib, "lib"), "flags": flags, "sheet": val(kids(c, "sheetpath")[0], "names")}
        self.lib_pins = {val(p, "part"): {val(q, "num"): val(q, "name") for g in kids(p, "pins") for q in kids(g, "pin")}
                         for p in kids(kids(root, "libparts")[0], "libpart")}
        self.nets: dict[str, set[str]] = {}
        self.raw_names: dict[str, set[str]] = defaultdict(set)
        self.open: set[str] = set()
        for n in kids(kids(root, "nets")[0], "net"):
            raw = val(n, "name")
            pins = {f"{val(x, 'ref')}.{val(x, 'pin')}" for x in kids(n, "node")}
            if raw.startswith("unconnected-("):
                self.open |= pins
                continue
            short = raw.rsplit("/", 1)[-1]
            self.raw_names[short].add(raw)
            self.nets.setdefault(short, set()).update(pins)
        self.net_of = {p: n for n, pins in self.nets.items() for p in pins}

    def pin_name(self, ref: str, pin: str) -> str:
        return self.lib_pins[self.comps[ref]["part"]][pin]


def section(md: str, title: str) -> str:
    m = re.search(rf"^(#+) {re.escape(title)}.*?$(.*?)(?=^#{{1,3}} |\Z)", md, re.M | re.S)
    if not m:
        raise ValueError(f"section not found: {title}")
    return m[2]


def tables(text: str) -> list[list[dict[str, str]]]:
    out, block = [], []
    for line in [*text.splitlines(), ""]:
        if line.startswith("|"):
            block.append([c.strip() for c in line.strip().strip("|").split("|")])
        elif block:
            out.append([dict(zip(block[0], r)) for r in block[2:]])
            if any(len(r) != len(block[0]) for r in block):
                raise ValueError(f"uneven table: {block[0]}")
            block = []
    return out


def spread(cell: str) -> list[str]:
    """'1, 40' -> 1 40; '28–30' -> 28 29 30; '27–12' counts down; 'SW1–SW16', 'IO35, 36, 37', 'DB0–DB15'."""
    out: list[str] = []
    prefix = ""
    for part in (p.strip() for p in cell.split(",")):
        ends = [e.strip() for e in part.split("–")]
        m = [re.fullmatch(r"([^\d]*(?:\d(?=[a-z]))?)(\d+|[a-z])", e) or re.fullmatch(r"()(.*)", e) for e in ends]
        if len(ends) == 2:
            a, b = m[0][2], m[1][2]
            if a.isdigit():
                step = 1 if int(b) >= int(a) else -1
                out += [f"{m[0][1]}{i}" for i in range(int(a), int(b) + step, step)]
            else:
                out += [f"{m[0][1]}{chr(i)}" for i in range(ord(a), ord(b) + 1)]
        else:
            if part.isdigit() and prefix:
                part = prefix + part
            out.append(part)
        prefix = m[0][1] or prefix
    return out


def plain(cell: str) -> str:
    return cell.replace("**", "").replace("`", "")


# ------------------------------------------------------------------------------------------------ what the record asks for
class Record:
    def __init__(self, folder: Path):
        self.arch = (folder / "architecture.md").read_text(encoding="utf-8")
        self.parts_md = (folder / "parts.md").read_text(encoding="utf-8")
        self.problems: list[str] = []
        self.pins: dict[str, str] = {}                 # "ref.pin" -> net
        self.two: dict[str, tuple[str, str]] = {}      # two-pin parts, either way round
        self.open: set[str] = set(OPEN_IN_WORDS)
        self.names: dict[str, str] = {}                # "ref.pin" -> printed name
        self.from_tables = 0
        self._ic_table("U2", "2.2 eFuse U2")
        self._ic_table("U3", "2.3 Buck U3")
        self._module()
        self._display()
        self.from_tables = len(self.pins) + len(self.open) - len(OPEN_IN_WORDS)
        self._sentences()
        self.tps = self._test_points()
        self.bom = self._bom()

    def _pin(self, key: str, net: str, where: str) -> None:
        if self.pins.get(key, net) != net:
            self.problems.append(f"record contradicts itself at {key}: {self.pins[key]} and {net} ({where})")
        self.pins[key] = net

    def _ic_table(self, ref: str, title: str) -> None:
        for r in tables(section(self.arch, title))[0]:
            self._pin(f"{ref}.{r['Pin']}", r["Net"], title)
            self.names[f"{ref}.{r['Pin']}"] = r["Name"]

    def _module(self) -> None:
        for r in tables(section(self.arch, "3. Module pin map"))[0]:
            pins, names = spread(r["Pin"]), spread(r["Name"])
            if len(names) == 1:
                names *= len(pins)
            if len(names) != len(pins):
                self.problems.append(f"module table row not understood: {r}")
            for p, n in zip(pins, names):
                self.names[f"U1.{p}"] = n
                if r["Net"] == "not connected":
                    self.open.add(f"U1.{p}")
                else:
                    self._pin(f"U1.{p}", r["Net"], "module table")
        if len([p for p in self.names if p.startswith("U1.")]) != 41:
            self.problems.append("module table does not cover 41 pins")

    def _display(self) -> None:
        for r in tables(section(self.arch, "4. Display connector J2"))[0]:
            panel, circ, names = spread(r["Panel pin"]), spread(r["J2 circuit"]), spread(r["Printed name"])
            if len(names) == 1:
                names *= len(panel)
            if len({len(panel), len(circ), len(names)}) != 1:
                self.problems.append(f"display table row not understood: {r}")
                continue
            cell = plain(r["Net or tie"])
            net, two = J2_CELLS.get(cell, (cell, {}))
            if cell not in J2_CELLS and not re.fullmatch(r"LCD_[A-Z]+", cell):
                self.problems.append(f"display table cell not understood: {cell}")
            self.two.update(two)
            for i, (p, c, n) in enumerate(zip(panel, circ, names)):
                if int(p) + int(c) != 41:
                    self.problems.append(f"display table: panel pin {p} at circuit {c}, not 41 - pin")
                self.names[f"J2.{c}"] = f"P{p}_{n}"
                if net is None:
                    self.open.add(f"J2.{c}")
                else:
                    self._pin(f"J2.{c}", net.replace("#", str(i + 1)), "display table")
        if len([p for p in self.names if p.startswith("J2.")]) != 40:
            self.problems.append("display table does not cover 40 circuits")

    def _sentences(self) -> None:
        flat = re.sub(r"\s+", " ", self.arch)
        for quote, two, pins in SENTENCES:
            if quote not in flat:
                self.problems.append(f"sentence no longer in architecture.md: {quote}")
            for ref, ab in two.items():
                if ref in self.two and set(self.two[ref]) != set(ab):
                    self.problems.append(f"record contradicts itself at {ref}")
                self.two[ref] = ab
            for p, n in pins.items():
                self._pin(p, n, quote)

    def _test_points(self) -> Counter:
        out: Counter = Counter()
        for r in tables(section(self.arch, "5. Test points"))[0]:
            m = re.fullmatch(r"(\w+) ×(\d+)", r["Name"])
            names = [m[1]] * int(m[2]) if m else []
            first = ""
            for n in [] if m else spread(r["Name"]):
                if n.startswith("_"):
                    n = first + n
                else:
                    first = n.split("_")[0]
                names.append(n)
            out.update(names)
        return out

    def _bom(self) -> dict[str, dict]:
        out: dict[str, dict] = {}
        mpn = ""
        for title in ("1. Semiconductors and module", "2. Magnetics, connectors", "3. Capacitors", "4. Resistors"):
            for r in tables(section(self.parts_md, title))[0]:
                cell = r.get("Part (MPN)") or r["MPN"]
                bold = re.findall(r"\*\*(.+?)\*\*", cell)
                extra = plain(cell)
                if cell == "same":
                    pass
                elif bold:
                    mpn = bold[0].split(",")[0]
                else:
                    self.problems.append(f"parts.md: no part number in: {cell}")
                if r["Ref"] == "–":
                    out["key tops"] = {"cell": extra}
                    continue
                maker = r.get("Maker, package") or r.get("Maker") or ""
                for ref in spread(r["Ref"]):
                    out[ref] = {"mpn": mpn, "maker": maker.split(",")[0], "value": r.get("Value", ""), "cell": extra,
                                                  "files": re.findall(r"`([^`]+\.pdf)`", " ".join(r.values())), "title": title}
        return out


# ------------------------------------------------------------------------------------------------ gates
class Gates:
    def __init__(self, kicad: Path, design: Path, firmware: Path, work: Path):
        self.kicad, self.design, self.firmware, self.work = kicad, design, firmware, work
        self.results: list[tuple[str, str, list[str]]] = []      # name, what was compared, failures

    def add(self, name: str, what: str, bad: list[str]) -> None:
        self.results.append((name, what, bad))

    def run(self) -> "Gates":
        root = self.kicad / f"{PROJECT_NAME}.kicad_sch"
        self._erc(root)
        try:
            export_netlist(root, self.work / "netlist.net")             # the one that goes to the board: parts on the board only
            self.net = Netlist(self._with_off_board_parts())
            self.rec = Record(self.design)
        except (RuntimeError, ValueError, KeyError) as e:
            self.add("read", "netlist and record can be read", [str(e)[:300]])
            return self
        self.add("record", f"tables read, {len(SENTENCES)} quoted sentences still there", self.rec.problems)
        self._connections()
        self._open_pins()
        self._bom()
        self._footprints()
        self._names()
        self._panel()
        self._test_points()
        self._reset()
        self._firmware()
        return self

    def _with_off_board_parts(self) -> Path:
        """KiCad leaves parts marked "not on board" out of the netlist. For the comparison they are put back, in a copy."""
        full = self.work / "full"
        shutil.copytree(self.kicad, full, dirs_exist_ok=True)
        off = 0
        for p in full.glob("*.kicad_sch"):
            text = p.read_text(encoding="utf-8")
            off += text.count("(on_board no)")
            p.write_text(text.replace("(on_board no)", "(on_board yes)"), encoding="utf-8")
        self.off_board = off
        export_netlist(full / f"{PROJECT_NAME}.kicad_sch", self.work / "full.net")
        return self.work / "full.net"

    def _erc(self, root: Path) -> None:
        bad = []
        pro = json.loads((self.kicad / f"{PROJECT_NAME}.kicad_pro").read_text(encoding="utf-8"))
        off = [k for k, v in pro["erc"]["rule_severities"].items() if v not in ("error", "warning")]
        if off != ["simulation_model_issue"]:
            bad.append(f"ERC rules switched off: {off}")
        if len(pro["erc"]["rule_severities"]) < 40:
            bad.append("ERC rule list incomplete")
        if pro["erc"]["erc_exclusions"]:
            bad.append("ERC exclusions present")
        try:
            e, w, self.erc_text = erc(root, self.work / "erc.rpt")
            if e or w:
                bad += [f"{e} errors, {w} warnings"] + re.findall(r"^\[.*$", self.erc_text, re.M)[:6]
            ignored = self.erc_text.split("Ignored checks:")[-1].strip().splitlines()
            if [x.strip(" -") for x in ignored if x.strip()] != ["SPICE model issue"]:
                bad.append(f"ignored checks: {ignored}")
        except RuntimeError as x:
            bad.append(str(x)[:300])
        self.add("erc", "0 errors, 0 warnings, no exclusions, every rule on but the simulation-model one", bad)

    def _connections(self) -> None:
        net, rec, bad = self.net, self.rec, []
        for short, raws in net.raw_names.items():
            if len(raws) > 1:
                bad.append(f"net name {short} used for {len(raws)} separate nets: {sorted(raws)}")
        have = dict(net.net_of)
        for key, want in sorted(rec.pins.items()):
            got = have.pop(key, None)
            if got != want:
                bad.append(f"{key}: record {want}, schematic {got or ('open' if key in net.open else 'no such pin')}")
        for ref, want in sorted(rec.two.items()):
            got = sorted(str(have.pop(f"{ref}.{i}", None)) for i in (1, 2))
            if got != sorted(want):
                bad.append(f"{ref}: record between {' and '.join(sorted(want))}, schematic {' and '.join(got)}")
        for key, got in sorted(have.items()):
            if not re.fullmatch(r"TP\d+\.1", key):
                bad.append(f"{key} on {got}: not in the record")
        n_pins = len(rec.pins) + 2 * len(rec.two)
        self.add("connections", f"{n_pins} pins ({rec.from_tables} from tables, the rest from quoted sentences) on {len(net.nets)} nets, compared both ways", bad)

    def _open_pins(self) -> None:
        got, want = self.net.open, self.rec.open
        bad = [f"{p}: should be connected or marked, is open" for p in sorted(got - want)] + [f"{p}: should be open" for p in sorted(want - got)]
        flags = sum(len(re.findall(r"^\t\(no_connect$", p.read_text(encoding="utf-8"), re.M)) for p in self.kicad.glob("*.kicad_sch"))
        if flags != NC_COUNT or len(got) != NC_COUNT:
            bad.append(f"{flags} no-connect flags and {len(got)} open pins, expected {NC_COUNT}")
        self.add("no-connects", f"exactly {NC_COUNT} open pins, each one named in the record, each with a flag", bad)

    def _bom(self) -> None:
        bad = []
        comps = {r: c for r, c in self.net.comps.items() if not r.startswith("TP")}
        want = {r: b for r, b in self.rec.bom.items() if r != "key tops"}
        bad += [f"{r}: in the schematic, not in parts.md" for r in sorted(set(comps) - set(want))]
        bad += [f"{r}: in parts.md, not in the schematic" for r in sorted(set(want) - set(comps))]
        manifests = "\n".join(p.read_text(encoding="utf-8") for p in sorted((BOARD / "datasheets").glob("manifest*.md")))
        for ref in sorted(set(comps) & set(want)):
            c, w, f = comps[ref], want[ref], comps[ref]["fields"]
            if f.get("MPN") != w["mpn"]:
                bad.append(f"{ref}: MPN {f.get('MPN')}, parts.md {w['mpn']}")
            if w["value"]:                                        # resistors and capacitors: "130 Ω 1 % 1206, 0.25 W"
                size = (re.search(r"\b(0603|1206|1210)\b", w["value"]) or ["", "0603"])[1]
                text = re.sub(r"\s+", " ", re.sub(rf"\b{size}\b,?", "", w["value"]).replace(",", "")).replace(" type", "").strip()
                if c["value"] != text:
                    bad.append(f"{ref}: value {c['value']}, parts.md {text}")
                if size not in c["footprint"]:
                    bad.append(f"{ref}: footprint {c['footprint']}, parts.md {size}")
            elif ref == "L1":
                if c["value"] != "2.2 µH 20 %" or "2.2 µH ±20 %" not in self.rec.parts_md:
                    bad.append(f"L1: value {c['value']}")
            elif not (c["value"].split(" red")[0] in w["cell"]):
                bad.append(f"{ref}: value {c['value']}, parts.md {w['cell']}")
            short = {"Texas Instruments": "TI", "Analog Devices": "ADI", "Alpha & Omega Semiconductor": "AOS", "Newhaven Display": "Newhaven"}
            maker = f.get("Manufacturer", "")
            if w["maker"] and short.get(maker, maker) != w["maker"]:
                bad.append(f"{ref}: maker {maker}, parts.md {w['maker']}")
            if not w["maker"] and not {"3. Capacitors": "Murata", "4. Resistors": "Susumu" if w["mpn"].startswith("RG") else "KOA Speer"}[w["title"]] == maker:
                bad.append(f"{ref}: maker {maker}")
            ds = f.get("Datasheet file", "")
            # The manifest row must name both the file and the exact part number.
            rows = [ln for ln in manifests.splitlines() if ds and f"`{ds}`" in ln]
            if not any(w["mpn"].replace("(LF)(SN)", "") in ln for ln in rows):
                bad.append(f"{ref}: no manifest row with both {ds or 'a datasheet'} and {w['mpn']}")
            if not f.get("Datasheet", "").endswith("/" + ds):
                bad.append(f"{ref}: datasheet link does not lead to {ds}")
            bought = f.get("Bought with it", "")
            if ref == "J3" and not all(x in w["cell"] and x in bought for x in ("XHP-2", "SXH-001T-P0.6")):
                bad.append("J3: housing or contacts missing")
            if ref == "DS1" and not ("Rev1B only" in w["cell"] and "Rev1B only" in bought):
                bad.append("DS1: Rev1B note missing")
        for ref, c in self.net.comps.items():
            if ref.startswith("TP") and "exclude_from_bom" not in c["flags"]:
                bad.append(f"{ref}: must not be in the parts list")
        tops = Counter(c["fields"].get("Key top", "").split(" ")[0] for r, c in comps.items() if r.startswith("SW"))
        cell = self.rec.bom.get("key tops", {}).get("cell", "")
        for t in tops:
            if not t or t[-5:] not in cell:
                bad.append(f"key top {t or '(none)'} not in parts.md")
        m = re.search(r"Count: (\d+) resistors in (\d+) part numbers, (\d+) capacitors in (\d+), (\d+) semiconductors", self.rec.parts_md)
        kinds = {k: [c["fields"].get("MPN") for r, c in comps.items() if re.match(k + r"\d", r)] for k in ("R", "C", "U", "Q")}
        got = (len(kinds["R"]), len(set(kinds["R"])), len(kinds["C"]), len(set(kinds["C"])), len(kinds["U"]) + len(kinds["Q"]))
        if not m or tuple(map(int, m.groups())) != got:
            bad.append(f"counts {got}, parts.md {m and m.groups()}")
        self.add("bom", f"{len(comps)} parts: reference, part number, value, size, maker, datasheet file and its manifest row", bad)

    def _footprints(self) -> None:
        import pcbnew
        bad, seen = [], {}
        pretty = self.kicad / "soundbox.pretty"
        no_fp = []
        for ref, c in sorted(self.net.comps.items()):
            if not c["footprint"]:
                no_fp.append(ref)
                continue
            lib, name = c["footprint"].split(":", 1)
            key = (c["part"], name)
            if key not in seen:
                fp = pcbnew.PCB_IO_KICAD_SEXPR().FootprintLoad(str(pretty), name) if (pretty / f"{name}.kicad_mod").exists() else None
                pads = {p.GetNumber() for p in fp.Pads() if p.GetNumber()} if fp else set()
                pins = set(self.net.lib_pins[c["part"]])
                seen[key] = f"{ref}: symbol {c['part']} and footprint {name} differ in {sorted(pads ^ pins)}" if pads != pins else ""
                if not fp or lib != "soundbox":
                    seen[key] = f"{ref}: footprint {c['footprint']} is not in the project library"
            if seen[key]:
                bad.append(seen[key].replace(seen[key].split(":")[0], ref, 1))
        if no_fp != ["DS1", "LS1"] or self.off_board != 2:
            bad.append(f"parts without a footprint: {no_fp}, marked as off the board: {self.off_board}; expected DS1 and LS1")
        geo, self.fp_table = sb_footprint_check.check(pretty)
        self.add("symbol pins = pads", f"{len(seen)} symbol and footprint pairs", bad)
        self.add("footprint drawings", f"{len(self.fp_table)} dimensions in {len(sb_footprint_check.CHECKS)} footprints against the makers' drawings", geo)

    def _names(self) -> None:
        """Printed pin names: record against symbol. For J2 this proves circuit = 41 - panel pin on the sheet."""
        bad = []
        for key, want in sorted(self.rec.names.items()):
            ref, pin = key.split(".")
            try:
                got = self.net.pin_name(ref, pin)
            except KeyError:
                bad.append(f"{key}: no such pin")
                continue
            if got.split("/")[0] != want.split("/")[0] if ref != "J2" else got != want:
                bad.append(f"{key}: symbol says {got}, record {want}")
        self.add("pin names", f"{len(self.rec.names)} pins of U1, U2, U3 and J2 carry the printed name; J2 circuit = 41 - panel pin", bad)

    def _panel(self) -> None:
        """Panel pin to circuit once more, from the drawings' geometry and the footprint file (sb_connector.py)."""
        bad = []
        try:
            pairs = sb_connector.pairs(self.kicad / "soundbox.pretty")
        except (ValueError, AssertionError, KeyError) as e:
            pairs, bad = {}, [str(e)]
        for pin, circuit in sorted(pairs.items()):
            got = self.net.pin_name("J2", str(circuit))
            if not got.startswith(f"P{pin}_"):
                bad.append(f"panel pin {pin} lands on circuit {circuit}, the symbol calls that circuit {got}")
        self.add("panel to connector", f"{len(pairs)} tail contacts laid over the pads to scale, against the symbol", bad)

    def _test_points(self) -> None:
        bad = []
        tps = {r: c for r, c in self.net.comps.items() if r.startswith("TP")}
        got = Counter()
        for ref, c in tps.items():
            net = self.net.net_of.get(f"{ref}.1", "open")
            got[net] += 1
            if c["value"].split(" ")[0] != net:
                bad.append(f"{ref} is labelled {c['value']} but sits on {net}")
        for n in sorted(set(got) | set(self.rec.tps)):
            if got[n] != self.rec.tps[n]:
                bad.append(f"{n}: {got[n]} test pads, record {self.rec.tps[n]}")
        if sum(got.values()) != TP_COUNT or f"{TP_COUNT} in total" not in self.rec.arch:
            bad.append(f"{sum(got.values())} test pads, expected {TP_COUNT}")
        for n in ("EFUSE_ILM", "BUCK_SW"):
            if got[n]:
                bad.append(f"{n} must have no test pad")
        big = {r: str(self.net.net_of.get(f"{r}.1")) for r, c in tps.items() if c["footprint"].endswith("D1.5mm") and c["sheet"] == "/module/"}
        with (BOARD / "layout" / "placement.csv").open(encoding="utf-8") as f:
            placed = {r["ref"]: float(r["x"]) for r in csv.DictReader(f)}
        page = (self.kicad / "module.kicad_sch").read_text(encoding="utf-8")
        drawn = {m[2]: float(m[1]) for m in re.finditer(r'^\t\t\(at (\S+) \S+ [^)]*\)(?:(?!^\t\)).)*?\(property "Reference" "(TP\d+)"', page, re.M | re.S)}
        for where, x in (("on the page", drawn), ("on the board", placed)):
            order = [big[r] for r in sorted(big, key=lambda r: x.get(r, -1))]
            if order != FIXTURE:
                bad.append(f"fixture row {where}: {order}, expected {FIXTURE}")
        if f"{', '.join(FIXTURE)} in one row" not in re.sub(r"\s+", " ", self.rec.arch):
            bad.append("the record gives the fixture row in another order")
        self.no_tp = sorted(n for n in self.net.nets if not got[n])
        self.add("test points", f"{sum(got.values())} pads on {len(got)} nets, each on the net it is labelled with; {len(self.no_tp)} nets have none by the record", bad)

    def _reset(self) -> None:
        bad = []
        for n in OFF_IN_RESET:
            pins = {p for p in self.net.nets.get(n, set()) if p.startswith("U1.")}
            if len(pins) != 1:
                bad.append(f"{n} sits on {sorted(pins)}, expected one module pin")
            bad += [f"{n} is on {p[3:]}: {HIGH_IN_RESET[p]}" for p in sorted(pins) if p in HIGH_IN_RESET]
        self.add("off in reset", f"{', '.join(OFF_IN_RESET)}: on module pins that neither pull nor pulse high before the firmware runs", bad)

    def _firmware(self) -> None:
        bad = []
        header = (self.firmware / "platform/sb_board/include/sb_board.h").read_text(encoding="utf-8")
        gpio = {}
        for key, name in self.rec.names.items():
            m = re.fullmatch(r"IO(\d+)", name)
            if key.startswith("U1.") and m:
                gpio[int(m[1])] = self.net.net_of.get(key, "open")
        names = {"CC1": "CC1_SENSE", "CC2": "CC2_SENSE", "LCD_RESET": "LCD_RES", "BACKLIGHT": "BL_PWM", "AMP_SD_MODE": "AMP_SD"}
        pins = {names.get(n, n): int(g) for n, g in re.findall(r"#define SB_PIN_(\w+)\s+(\d+)", header)}
        for what, arr in re.findall(r"#define SB_PINS_KEY_(ROW|COL)S\s*\{([^}]*)\}", header):
            pins.update({f"KEY_{what}{i}": int(g) for i, g in enumerate(arr.split(","))})
        for n, g in sorted(pins.items()):
            if gpio.get(g) != n:
                bad.append(f"firmware has {n} on GPIO{g}, schematic has {gpio.get(g)} there")
        if len(pins) < 22:
            bad.append(f"only {len(pins)} pins found in sb_board.h")
        src = (self.firmware / "components/keypad/src/sb_keypad.c").read_text(encoding="utf-8")
        keys = re.findall(r"SB_KEY_(\w+)", src.split("KEY_MAP[SB_KEYPAD_ROWS][SB_KEYPAD_COLS] = {")[1].split("};")[0])
        for i, k in enumerate(keys):
            got = self.net.comps.get(f"SW{i + 1}", {"fields": {}})["fields"].get("Key")
            if got != {"DOT": "."}.get(k, k):
                bad.append(f"SW{i + 1} is {got}, firmware key map has {k}")
        self.add("firmware", f"{len(pins)} GPIO numbers of sb_board.h and {len(keys)} keys of the key map", bad)


def rebuild_gate(work: Path) -> tuple[str, str, list[str]]:
    """The delivered files equal a fresh run of the generators: nothing was edited by hand."""
    import sb_build
    import sb_footprints
    fresh = work / "fresh"
    sb_build.build(fresh)
    sb_footprints.build(fresh / "soundbox.pretty")
    names = {p.relative_to(fresh) for p in fresh.rglob("*") if p.is_file()} | {p.relative_to(HERE / "kicad") for p in (HERE / "kicad").rglob("*") if p.is_file()}
    names = {n for n in names if n.suffix != ".kicad_prl"}
    bad = [f"{n}: differs from a fresh build" for n in sorted(names)
           if not (fresh / n).exists() or not (HERE / "kicad" / n).exists() or not filecmp.cmp(fresh / n, HERE / "kicad" / n, shallow=False)]
    return "generated", f"{len(names)} files equal a fresh build", bad


def private_gate() -> tuple[str, str, list[str]]:
    words = re.compile("|".join(["/ho" + "me/", "/t" + "mp/", "Users" + r"[\\/]", "scratch" + "pad", "clau" + "de"]), re.I)
    files = [p for p in HERE.rglob("*") if p.is_file() and p.suffix not in (".pyc", ".kicad_prl")]
    bad = [f"{p.relative_to(HERE)}: at byte {m.start()}" for p in files for m in [words.search(p.read_bytes().decode("utf-8", "ignore"))] if m]
    return "no private paths", f"{len(files)} files", bad


def write_outputs(g: Gates) -> None:
    out = HERE / "output"
    out.mkdir(exist_ok=True)
    clean = re.sub(r'\(source "[^"]*/([^"/]+)"\)', r'(source "\1")', (g.work / "netlist.net").read_text(encoding="utf-8"))
    clean = re.sub(r'(\(design\s+\(source "[^"]+"\)\s+)\(date "[^"]*"\)\s+', r"\1", clean)
    (out / "soundbox-main.net").write_text(clean, encoding="utf-8")
    text = re.sub(r"^ERC report \([^)]*\)", "ERC report", g.erc_text)
    (out / "erc-report.txt").write_text(text, encoding="utf-8")
    (out / "footprint-check.md").write_text(sb_footprint_check.report(g.fp_table), encoding="utf-8")
    groups: dict[tuple, list[str]] = defaultdict(list)
    for r, c in g.net.comps.items():
        if not r.startswith("TP"):
            f = c["fields"]
            groups[(f["MPN"], f["Manufacturer"], c["value"], c["footprint"].split(":")[-1] or "off the board", f["Datasheet file"], f.get("Bought with it", ""))].append(r)
    tops = Counter(c["fields"]["Key top"] for r, c in g.net.comps.items() if r.startswith("SW"))

    def order(r: str) -> tuple[str, int]:
        m = re.fullmatch(r"([A-Z]+)(\d+)", r)
        return m[1], int(m[2])
    buf = io.StringIO()
    w = csv.writer(buf, lineterminator="\n")
    w.writerow(["References", "Quantity", "Part number", "Maker", "Value", "Footprint", "Datasheet file", "Bought with it"])
    for key, refs in sorted(groups.items(), key=lambda kv: order(min(kv[1], key=order))):
        w.writerow([" ".join(sorted(refs, key=order)), len(refs), *key])
    for t, n in sorted(tops.items()):
        mpn, colour = t.split(" ", 1)
        w.writerow(["key tops", n, mpn, "Omron/Aratas", colour, "off the board", "aratas-omron-B32-A077-E1-08.pdf", ""])
    (out / "bom.csv").write_text(buf.getvalue(), encoding="utf-8")
    lines = ["Net | Pins", "--- | ---"] + [f"{n} | {' '.join(sorted(p, key=lambda x: (order(x.split('.')[0]), x)))}" for n, p in sorted(g.net.nets.items())]
    (out / "nets.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    with tempfile.TemporaryDirectory() as t:              # plotted from a copy, so KiCad leaves no settings file behind
        shutil.copytree(HERE / "kicad", Path(t) / "kicad")
        run(["kicad-cli", "sch", "export", "pdf", "--no-background-color", "--exclude-pdf-property-popups", "-o", str(Path(t) / "s.pdf"), str(Path(t) / "kicad" / f"{PROJECT_NAME}.kicad_sch")])
        shutil.copyfile(Path(t) / "s.pdf", out / "soundbox-main-schematic.pdf")


def summary(results: list[tuple[str, str, list[str]]]) -> str:
    out = []
    for name, what, bad in results:
        out.append(f"{'FAIL' if bad else 'pass'}  {name}: {what}")
        out += [f"        {b}" for b in bad]
    failed = sum(bool(b) for _, _, b in results)
    return "\n".join([*out, "", f"{len(results)} gates, {failed} failed"]) + "\n"


def main() -> int:
    with tempfile.TemporaryDirectory() as t:
        work = Path(t)
        shutil.copytree(HERE / "kicad", work / "kicad", ignore=shutil.ignore_patterns("*.kicad_prl"))
        g = Gates(work / "kicad", BOARD / "design", REPO / "firmware", work).run()
        g.results.append(rebuild_gate(work))
        if "--no-output" not in sys.argv and hasattr(g, "fp_table"):
            write_outputs(g)
        g.results.append(private_gate())
        text = summary(g.results)
        if "--no-output" not in sys.argv:
            extra = "\nNets without a test pad: " + ", ".join(g.no_tp) + "\n" if hasattr(g, "no_tp") else ""
            (HERE / "output" / "gate-results.txt").write_text(text + extra, encoding="utf-8")
        print(text, end="")
        return int(any(bad for _, _, bad in g.results))


if __name__ == "__main__":
    sys.exit(main())
