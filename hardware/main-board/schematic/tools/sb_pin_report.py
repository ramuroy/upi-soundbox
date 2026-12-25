#!/usr/bin/env python3
"""Pin list for the self-review: every pin of every IC and connector, from the exported netlist, beside the name printed
in the datasheet.

    python3 tools/sb_pin_report.py             writes ../../reviews/2026-12-25-schematic-self-review/pins-from-netlist.md

The datasheet names are read from the text of the PDF pages (pdftotext), not typed. The PDFs are not in git; without them
the script stops. It uses neither the generators nor the design record. Exits non-zero if a name differs.
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sb_check import BOARD, HERE, Netlist  # noqa: E402

OUT = BOARD / "reviews" / "2026-12-25-schematic-self-review" / "pins-from-netlist.md"


def text(name: str, first: int, last: int) -> str:
    return subprocess.run(["pdftotext", "-layout", "-f", str(first), "-l", str(last), str(BOARD / "datasheets" / name), "-"],
                          check=True, capture_output=True, text=True).stdout


def u1() -> dict[str, str]:
    t = text("espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf", 11, 12)
    return {m[2]: m[1] for m in re.finditer(r"^\s+(\w+)(?: [a-c])?\s+(\d+)\s+(?:P|I|I/O/T)\s", t, re.M)}


def u2() -> dict[str, str]:
    t = text("ti-TPS2597-SLVSGG5D.pdf", 4, 4)
    out = {m[2]: m[1] for m in re.finditer(r"^\s+(EN/UVLO|IN|OUT|DVDT|GND|ILM|ITIMER)\s+(\d+)\s+(?:Analog|Power|Ground)", t, re.M)}
    # Pins 2, 3 and 4 have two names; the lines that name TPS25974x say which one holds for this part.
    lines = t.splitlines()
    for pin, name in (("2", "OVLO"), ("3", "PG"), ("4", "PGTH")):
        at = [i for i, ln in enumerate(lines) if re.match(rf"^\s+{name}\s+(Analog|Digital)", ln)]
        if at and any("TPS25974x" in ln for ln in lines[at[0] - 2:at[0] + 1]):
            out[pin] = name
    return out


def u3() -> dict[str, str]:
    return {m[2]: m[1] for m in re.finditer(r"^ (FB/VSET|PG|VOS|SW|GND|VIN|EN|MODE/S-CONF)\s+(\d)\s", text("ti-TPS629210-SLVSGE0B.pdf", 3, 3), re.M)}


def u4() -> dict[str, str]:
    """Figure 6-1, the left drawing of the first row: DBZ, pin 1 = GND."""
    t = text("ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf", 4, 4).split("Figure 6-1")[0]
    left = "\n".join(ln[:60] for ln in t.splitlines())
    a, b, c = re.search(r"(\w+)\s+1\s", left), re.search(r"(\w+)\s+2\s", left), re.search(r"3\s+(\w+)", left)
    return {"1": a[1], "2": "~{" + b[1] + "}", "3": c[1]}


def u5() -> dict[str, str]:
    t = text("adi-MAX98357A-MAX98357B-rev16.pdf", 15, 15).split("Pin Description")[1]
    out = {}
    for m in re.finditer(r"^\s+[A-C]\d\s+([\d, ]+?)\s{2,}(SD_MODE|VDD|OUTP|DIN|OUTN|BCLK|GND|LRCLK)\s", t, re.M):
        for p in m[1].split(","):
            out[p.strip()] = {"SD_MODE": "~{SD_MODE}"}.get(m[2], m[2])
    if re.search(r"GAIN_\s*\n\s+B2\s+2\s", t):
        out["2"] = "GAIN_SLOT"
    m = re.search(r"(5, 6),\s*\n\s+—\s+N\.C\..*\n\s+(12, 13)", t)
    out.update({p.strip(): "N.C." for p in f"{m[1]},{m[2]}".split(",")})
    if re.search(r"—\s+—\s+EP", t):
        out["17"] = "EP"                               # KiCad's number for the exposed pad; the datasheet gives none
    return out


def esd() -> dict[str, str]:
    t = text("ti-TPDxE05U06-SLVSBO7O.pdf", 4, 4)
    fig = t.split("Figure 4-3")[0]
    out = {}
    for m in re.finditer(r"(\S+)\s+(\d)\s+(\d+)\s+(NC|GND)", fig):
        out[m[2]], out[m[3]] = m[1].replace("–", "-"), m[4]
    return out


def j2() -> dict[str, str]:
    """Newhaven's table by panel pin; circuit = place where that contact lands (sb_connector.py)."""
    import sb_connector
    pair = sb_connector.pairs()
    t = text("newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf", 5, 5)
    names = {int(m[1]): m[2] for m in re.finditer(r"^\s+(\d+)\s+(\S+)\s+(?:Power Supply|-|MPU)\s", t, re.M)}
    if re.search(r"14-29\s+DB0-DB15", t):
        names.update({14 + i: f"DB{i}" for i in range(16)})
    return {str(pair[p]): f"P{p}_{n}" for p, n in names.items() if p <= 40}


SOURCES = {"U1": (u1, "espressif-ESP32-S3-WROOM-1 v1.8 p.11-12"), "U2": (u2, "ti-TPS2597-SLVSGG5D p.4"), "U3": (u3, "ti-TPS629210-SLVSGE0B p.3"),
           "U4": (u4, "ti-TLV803E p.4 figure 6-1"), "U5": (u5, "adi-MAX98357A p.15"), "U6": (esd, "ti-TPDxE05U06 p.4"), "U7": (esd, "ti-TPDxE05U06 p.4"),
           "U8": (esd, "ti-TPDxE05U06 p.4"), "J2": (j2, "newhaven rev11 p.5, molex SD-54132-064")}
ONLY_NET = {"J1": "drawing without readable text; compared by eye with gct-USB4105-drawing-revB4 p.1",
            "Q1": "no pin numbers in the datasheet; compared by eye with aos-AO3400A p.1", "D1": "compared by eye with kingbright-APT1608SURCK p.1",
            "J3": "jst-XH catalogue p.5; the speaker leads follow"}


def around(net: Netlist, me: str) -> str:
    """What hangs on the net of this pin. Two-pin parts are shown with their value and the net on their other side."""
    n = net.net_of.get(me)
    if n is None:
        return ""
    if n in ("GND",):
        return ""
    out = []
    for p in sorted(net.nets[n], key=lambda x: (re.sub(r"\d.*", "", x), int(re.search(r"\d+", x)[0]), x)):
        ref, pin = p.split(".", 1)
        if p == me or ref.startswith("TP") or (ref == me.split(".")[0]):
            continue
        c = net.comps[ref]
        pins = net.lib_pins[c["part"]]
        if set(pins) == {"1", "2"} and ref[0] in "RCL":
            out.append(f"{ref} {c['value'].replace(' 1 %', '')} to {net.net_of.get(ref + '.' + ('2' if pin == '1' else '1'))}")
        elif n not in ("3V3", "5V0", "VBUS"):
            out.append(p)
    tp = [p.split(".")[0] for p in net.nets[n] if p.startswith("TP")]
    text = "; ".join(out if len(out) < 9 else [*out[:8], f"and {len(out) - 8} more"])
    return text + (f" [{', '.join(sorted(tp))}]" if tp else "")


def main() -> int:
    net = Netlist(HERE / "output" / "soundbox-main.net")
    out = ["# Pins as they are in the netlist", "",
           "Written by `schematic/tools/sb_pin_report.py` from `schematic/output/soundbox-main.net`. The datasheet column is read from the",
           "text of the PDF, not typed. Test pads are in square brackets.", ""]
    wrong = total = 0
    for ref in [*SOURCES, *ONLY_NET]:
        c = net.comps[ref]
        names, src = (SOURCES[ref][0](), SOURCES[ref][1]) if ref in SOURCES else ({}, ONLY_NET[ref])
        pins = net.lib_pins[c["part"]]
        out += [f"## {ref} {c['value']}", "", f"Source: {src}.", "", "| Pin | Datasheet | Symbol | Net | On the same net |", "|---|---|---|---|---|"]
        for p in sorted(pins, key=lambda x: (re.sub(r"\d", "", x), int(re.sub(r"\D", "", x) or 0))):
            total += 1
            ds = names.get(p, "")
            ok = not names or ds.split("/")[0] == pins[p].split("/")[0] or (ref == "J2" and p == "MP") or (ref == "J2" and ds == pins[p])
            wrong += not ok
            out.append(f"| {p} | {ds or '–'}{'' if ok else ' **differs**'} | {pins[p]} | {net.net_of.get(f'{ref}.{p}', 'open')} | {around(net, f'{ref}.{p}')} |")
        if names and set(names) - set(pins):
            wrong += 1
            out.append(f"| | **missing in the symbol: {sorted(set(names) - set(pins))}** | | | |")
        out.append("")
    out.append(f"{total} pins listed, {wrong} differences between datasheet and symbol names.")
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(out[-1])
    return int(wrong > 0)


if __name__ == "__main__":
    sys.exit(main())
