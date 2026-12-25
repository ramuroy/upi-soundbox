#!/usr/bin/env python3
"""Proves that the gates of sb_check.py work: plants one fault at a time in a temporary copy and shows which gate sees it.

    python3 tools/sb_faults.py                 writes ../output/planted-faults.md

The delivered files are never touched. The "generated" gate would see every edited file, so it is left out here: each
fault must be caught by a gate that looks at the circuit, the parts or the record. Exits non-zero if a fault gets
through, if the expected gate stays silent, or if the untouched copy does not pass.
"""

from __future__ import annotations

import json
import re
import shutil
import sys
import tempfile
from collections.abc import Callable
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sb_check import BOARD, HERE, REPO, Gates  # noqa: E402
from sb_sch_lib import mm  # noqa: E402


class Copy:
    """A temporary copy of the project, the design record and the two firmware files the gates read."""

    def __init__(self, work: Path):
        self.kicad, self.design, self.firmware, self.work = work / "kicad", work / "design", work / "firmware", work
        shutil.copytree(HERE / "kicad", self.kicad, ignore=shutil.ignore_patterns("*.kicad_prl"))
        self.design.mkdir()
        for n in ("architecture.md", "parts.md"):
            shutil.copyfile(BOARD / "design" / n, self.design / n)
        for n in ("platform/sb_board/include/sb_board.h", "components/keypad/src/sb_keypad.c"):
            (self.firmware / n).parent.mkdir(parents=True)
            shutil.copyfile(REPO / "firmware" / n, self.firmware / n)

    def edit(self, path: Path, old: str, new: str, count: int = 1) -> None:
        text = path.read_text(encoding="utf-8")
        if text.count(old) != count:
            raise AssertionError(f"{path.name}: found {text.count(old)} times, expected {count}: {old[:60]}")
        path.write_text(text.replace(old, new), encoding="utf-8")

    def sheet(self, key: str) -> Path:
        return self.kicad / f"{key}.kicad_sch"

    def blocks(self, key: str, kind: str) -> list[str]:
        return re.findall(rf"^\t\({kind}\b.*?^\t\)\n", self.sheet(key).read_text(encoding="utf-8"), re.M | re.S)

    def part(self, key: str, ref: str) -> str:
        found = [b for b in self.blocks(key, "symbol") if f'(property "Reference" "{ref}"' in b]
        assert len(found) == 1, (ref, len(found))
        return found[0]

    def at(self, key: str, kind: str, x: float, y: float, what: str = "") -> str:
        """The one block of a kind that sits at x, y (u) and contains a text."""
        found = [b for b in self.blocks(key, kind) if re.search(rf"^\t\t\(at {re.escape(mm(x))} {re.escape(mm(y))}[ )]", b, re.M) and what in b]
        assert len(found) == 1, (kind, x, y, len(found))
        return found[0]

    def field(self, key: str, ref: str, old: str, new: str, count: int = 1) -> None:
        b = self.part(key, ref)
        assert b.count(old) == count, (ref, old, b.count(old))
        self.edit(self.sheet(key), b, b.replace(old, new))

    def pos(self, key: str, ref: str) -> tuple[float, float]:
        m = re.search(r"^\t\t\(at (\S+) (\S+) ", self.part(key, ref), re.M)
        return float(m[1]) / 1.27, float(m[2]) / 1.27


def swap(c: Copy, path: Path, a: str, b: str) -> None:
    text = path.read_text(encoding="utf-8")
    assert a in text and b in text, (a, b)
    path.write_text(text.replace(a, "\0").replace(b, a).replace("\0", b), encoding="utf-8")


def swapped_usb(c: Copy) -> None:
    swap(c, c.sheet("module"), '(global_label "USB_DP"', '(global_label "USB_DN"')


def missing_resistor(c: Copy) -> None:
    c.edit(c.sheet("buck-reset"), c.part("buck-reset", "R39"), "")


def wrong_value(c: Copy) -> None:
    c.field("power-input", "R3", '"3.32 kΩ 1 %"', '"2.32 kΩ 1 %"', c.part("power-input", "R3").count('"3.32 kΩ 1 %"'))


def lookalike(c: Copy) -> None:
    c.field("buck-reset", "U4", '(property "MPN" "TLV809EA29DBZR"', '(property "MPN" "TLV809ER29DBZR"')


def short(c: Copy) -> None:
    a, b = (c.pos_label("module", n) for n in ("LCD_MOSI", "LCD_CS"))
    wire = f'\t(wire\n\t\t(pts (xy {mm(a[0])} {mm(a[1])}) (xy {mm(b[0])} {mm(b[1])}))\n\t\t(stroke (width 0) (type default))\n\t\t(uuid "00000000-0000-4000-8000-000000000001")\n\t)\n'
    text = c.sheet("module").read_text(encoding="utf-8")
    c.sheet("module").write_text(text.replace("\t(sheet_instances", wire + "\t(sheet_instances") if "\t(sheet_instances" in text
                                 else text.rstrip()[:-1] + wire + ")\n", encoding="utf-8")


def _pos_label(self: Copy, key: str, net: str) -> tuple[float, float]:
    b = next(x for x in self.blocks(key, "global_label") if f'(global_label "{net}"' in x)
    m = re.search(r"\(at (\S+) (\S+) ", b)
    return float(m[1]) / 1.27, float(m[2]) / 1.27


Copy.pos_label = _pos_label


def _renumber(c: Copy, files: list[Path], symbol: str, change: Callable[[str], str]) -> None:
    """Change pin numbers in a symbol, in the library and in the copy the sheet carries."""
    for path in files:
        text = path.read_text(encoding="utf-8")
        start = re.search(rf'^(\t+)\(symbol "(?:soundbox:)?{re.escape(symbol)}"\n', text, re.M)
        end = text.index(f"\n{start[1]})\n", start.end())
        body = re.sub(r'\(number "([^"]+)"', lambda m: f'(number "{change(m[1])}"', text[start.start():end])
        path.write_text(text[:start.start()] + body + text[end:], encoding="utf-8")


def reversed_connector(c: Copy) -> None:
    _renumber(c, [c.kicad / "soundbox.kicad_sym", c.sheet("display")], "54132-4062", lambda n: str(41 - int(n)) if n.isdigit() else n)


def reversed_footprint(c: Copy) -> None:
    p = c.kicad / "soundbox.pretty" / "Molex_54132-4062_1x40_P0.5mm_BottomContact.kicad_mod"
    text = p.read_text(encoding="utf-8")
    p.write_text(re.sub(r'\(pad "(\d+)"', lambda k: f'(pad "{41 - int(k[1])}"', text), encoding="utf-8")


def swapped_efuse_pins(c: Copy) -> None:
    _renumber(c, [c.kicad / "soundbox.kicad_sym", c.sheet("power-input")], "TPS25974LRPWR", lambda n: {"9": "10", "10": "9"}.get(n, n))


def amplifier_on_pull_up(c: Copy) -> None:
    _renumber(c, [c.kicad / "soundbox.kicad_sym", c.sheet("module")], "ESP32-S3-WROOM-1-N16", lambda n: {"24": "32", "32": "24"}.get(n, n))


def moved_test_pad(c: Copy) -> None:
    x, y = c.pos("power-input", "TP18")
    b = c.at("power-input", "label", x, y + 2, "EFUSE_EN")
    c.edit(c.sheet("power-input"), b, b.replace('"EFUSE_EN"', '"EFUSE_OVLO"'))


def fixture_order(c: Copy) -> None:
    c.edit(c.design / "architecture.md", "CHIP_PU, BOOT, GND, U0RXD, U0TXD in one row", "GND, CHIP_PU, BOOT, U0RXD, U0TXD in one row")


def missing_no_connect(c: Copy) -> None:
    c.edit(c.sheet("module"), c.blocks("module", "no_connect")[0], "")


def mirrored_footprint(c: Copy) -> None:
    p = c.kicad / "soundbox.pretty" / "TI_RPW0010A_VQFN-HR-10_2x2mm.kicad_mod"
    text = p.read_text(encoding="utf-8")
    m = {"1": "10", "10": "1", "2": "9", "9": "2", "3": "8", "8": "3", "4": "7", "7": "4", "5": "6", "6": "5"}
    p.write_text(re.sub(r'\(pad "(\d+)"', lambda k: f'(pad "{m[k[1]]}"', text), encoding="utf-8")


def reversed_led(c: Copy) -> None:
    b = c.part("buck-reset", "D1")
    m = re.search(r"^\t\t\(at (\S+ \S+) (\d+)\)", b, re.M)
    c.edit(c.sheet("buck-reset"), b, b.replace(m[0], f"\t\t(at {m[1]} {(int(m[2]) + 180) % 360})", 1))


def erc_rule_off(c: Copy) -> None:
    p = c.kicad / "soundbox-main.kicad_pro"
    d = json.loads(p.read_text(encoding="utf-8"))
    d["erc"]["rule_severities"]["pin_not_connected"] = "ignore"
    p.write_text(json.dumps(d), encoding="utf-8")


def boot_capacitor(c: Copy) -> None:
    """A capacitor on the boot strap: the fault Espressif warns about (hardware guide p.18)."""
    cx, cy = c.pos("module", "C6")
    gnd = c.at("module", "symbol", cx, cy + 3, '(lib_id "soundbox:GND")')
    label = next(b for b in c.blocks("module", "label") if '"BOOT"' in b and re.search(rf"\(at {re.escape(mm(254))} ", b))
    m = re.search(r"\(at (\S+) (\S+) ", label)
    dx, dy = float(m[1]) - cx * 1.27, float(m[2]) - (cy - 3) * 1.27

    def shift(b: str, ref_old: str, ref_new: str, n: int) -> str:
        b = re.sub(r"\(at (\S+) (\S+) (\S+)\)", lambda k: f"(at {float(k[1]) + dx:g} {float(k[2]) + dy:g} {k[3]})", b)
        i = iter(range(1000))
        b = re.sub(r'\(uuid "[^"]+"\)', lambda k: f'(uuid "00000000-0000-4000-8000-{n:02d}{next(i):010d}")', b)
        return b.replace(f'"{ref_old}"', f'"{ref_new}"')
    gref = re.search(r'\(property "Reference" "([^"]+)"', gnd)[1]
    add = shift(c.part("module", "C6"), "C6", "C99", 11) + shift(gnd, gref, "#PWR0999", 12)
    c.edit(c.sheet("module"), gnd, gnd + add)


def wrong_footprint(c: Copy) -> None:
    old = "soundbox:TI_DRL0008A_SOT-5X3-8"
    c.field("buck-reset", "U3", old, "soundbox:TI_DQA0010A_USON-10_1x2.5mm", c.part("buck-reset", "U3").count(old))


def wrong_datasheet(c: Copy) -> None:
    c.field("buck-reset", "U3", '(property "Datasheet file" "ti-TPS629210-SLVSGE0B.pdf"', '(property "Datasheet file" "ti-TPS2597-SLVSGG5D.pdf"')


def swapped_key_rows(c: Copy) -> None:
    x = mm(153)
    for b in [b for b in c.blocks("keypad", "label") if re.search(rf"\(at {re.escape(x)} ", b)]:
        for a, z in (("SW_ROW2", "SW_ROW3"), ("SW_ROW3", "SW_ROW2")):
            if f'"{a}"' in b:
                c.edit(c.sheet("keypad"), b, b.replace(a, z))
                break


def strap_to_5v(c: Copy) -> None:
    """IM1 and IM2 pulled to 5 V: the panel input stands 3.3 V."""
    x, y = c.pos("display", "R37")
    b = c.at("display", "symbol", x - 3, y, '(lib_id "soundbox:3V3")')
    c.edit(c.sheet("display"), b, b.replace('"soundbox:3V3"', '"soundbox:5V0"').replace('"Value" "3V3"', '"Value" "5V0"'))


def open_ground(c: Copy) -> None:
    x, y = c.pos("power-input", "R12")
    c.edit(c.sheet("power-input"), c.at("power-input", "symbol", x, y + 3, '(lib_id "soundbox:GND")'), "")


def record_pin_changed(c: Copy) -> None:
    c.edit(c.design / "architecture.md", "| 5 | IO5 | I2S_LRCLK |", "| 5 | IO5 | I2S_BCLK |")


def record_sentence_changed(c: Copy) -> None:
    c.edit(c.design / "architecture.md", "R35 5.1 kΩ pulls CSX to 3V3", "R35 5.1 kΩ pulls CSX to GND")


def record_part_changed(c: Copy) -> None:
    c.edit(c.design / "parts.md", "**DFE252012F-2R2M=P2**", "**DFE252012F-1R0M=P2**")


def firmware_pin_changed(c: Copy) -> None:
    c.edit(c.firmware / "platform/sb_board/include/sb_board.h", "#define SB_PIN_LCD_DC 13", "#define SB_PIN_LCD_DC 14")


# what is planted, how, the gate that must see it
FAULTS: list[tuple[str, Callable[[Copy], None], str]] = [
    ("USB D+ and D− swapped at the module", swapped_usb, "connections"),
    ("R39 (reset series resistor) missing", missing_resistor, "bom"),
    ("R3 drawn as 2.32 kΩ instead of 3.32 kΩ", wrong_value, "bom"),
    ("U4 ordered as TLV809ER29DBZR, a lookalike with another pinout", lookalike, "bom"),
    ("LCD_MOSI and LCD_CS shorted by a wire", short, "connections"),
    ("J2 numbered the other way round (circuit = panel pin)", reversed_connector, "pin names"),
    ("J2 footprint with circuit 1 on the wrong side", reversed_footprint, "panel to connector"),
    ("U2 pins 9 and 10 (ILM, ITIMER) swapped in the symbol", swapped_efuse_pins, "pin names"),
    ("AMP_SD on GPIO39, which has a pull-up in reset", amplifier_on_pull_up, "off in reset"),
    ("Test pad TP18 on EFUSE_OVLO instead of EFUSE_EN", moved_test_pad, "test points"),
    ("The programming row in another order in the design record", fixture_order, "test points"),
    ("A no-connect flag missing at the module", missing_no_connect, "no-connects"),
    ("U2 footprint numbered mirrored, as seen from below", mirrored_footprint, "footprint drawings"),
    ("Power light D1 the wrong way round", reversed_led, "connections"),
    ("ERC rule \"pin not connected\" switched off", erc_rule_off, "erc"),
    ("A capacitor added on the BOOT strap", boot_capacitor, "connections"),
    ("U3 with the footprint of the ESD array", wrong_footprint, "symbol pins = pads"),
    ("U3 pointing to the datasheet of U2", wrong_datasheet, "bom"),
    ("Keypad rows 2 and 3 swapped at the switches", swapped_key_rows, "connections"),
    ("R37 (IM1, IM2) pulled to 5V0 instead of 3V3", strap_to_5v, "connections"),
    ("Ground missing at R12, so the lockout never trips correctly", open_ground, "connections"),
    ("Design record: IO5 carries another net", record_pin_changed, "connections"),
    ("Design record: sentence about R35 changed", record_sentence_changed, "record"),
    ("Design record: another coil", record_part_changed, "bom"),
    ("Firmware: LCD_DC on another GPIO", firmware_pin_changed, "firmware"),
]


def gates_on(plant: Callable[[Copy], None] | None) -> list[tuple[str, str, list[str]]]:
    with tempfile.TemporaryDirectory() as t:
        c = Copy(Path(t))
        if plant:
            plant(c)
        return Gates(c.kicad, c.design, c.firmware, c.work).run().results


def main() -> int:
    ok = not any(bad for _, _, bad in gates_on(None))
    lines = ["# Planted faults", "", "Written by `tools/sb_faults.py`. One fault at a time in a temporary copy; the gates of `tools/sb_check.py` run on the copy.",
             "The gate \"generated\" (files equal a fresh build) is left out because it would see every edited file.", "",
             f"Untouched copy: {'all gates pass' if ok else '**FAILS**'}.", "", "| # | Fault | Caught by | First message of the expected gate |", "|---|---|---|---|"]
    print("untouched copy:", "pass" if ok else "FAILS")
    caught = 0
    for i, (what, plant, gate) in enumerate(FAULTS, 1):
        hits = {name: bad for name, _, bad in gates_on(plant) if bad}
        good = gate in hits
        caught += good
        ok &= good
        first = hits[gate][0].replace("|", "/")[:160] if good else "**expected gate silent**"
        lines.append(f"| {i} | {what} | {', '.join(hits) or '**nothing**'} | {first} |")
        print(f"{i:2} {'caught' if good else 'MISSED'}  {what}: {', '.join(hits) or 'nothing'}")
    lines += ["", f"{caught} of {len(FAULTS)} faults caught by the expected gate."]
    print(lines[-1])
    (HERE / "output").mkdir(exist_ok=True)
    (HERE / "output" / "planted-faults.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
