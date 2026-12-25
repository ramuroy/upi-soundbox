# Main board schematic

Draft for review, 25 Dec 2026. Not released for layout. KiCad 10. The circuit comes from
[`../design/architecture.md`](../design/architecture.md) and [`../design/parts.md`](../design/parts.md); if they and this
folder disagree, the check fails.

| Look at | For |
|---|---|
| [`output/soundbox-main-schematic.pdf`](output/soundbox-main-schematic.pdf) | The seven pages, A3 |
| [`drawings/display-connector.pdf`](drawings/display-connector.pdf) | Panel, tail and J2 to scale: which panel pin lands on which circuit |
| [`output/gate-results.txt`](output/gate-results.txt) | Result of every check |
| [`output/planted-faults.md`](output/planted-faults.md) | Faults planted to prove the checks |
| [`output/footprint-check.md`](output/footprint-check.md) | Every footprint against the maker's drawing |
| [`output/bom.csv`](output/bom.csv), [`output/nets.txt`](output/nets.txt), [`output/soundbox-main.net`](output/soundbox-main.net) | Parts list, nets, netlist |
| [`../reviews/2026-12-25-schematic-self-review/`](../reviews/2026-12-25-schematic-self-review/README.md) | Self-review, pin by pin. The independent review is still to do |
| `kicad/` | The KiCad project. Open `soundbox-main.kicad_pro` |

## Change something

Nothing in `kicad/` is edited by hand; the next run would overwrite it and the check would report it.

1. Change the design record first.
2. Change the generator in `tools/`: `sb_parts.py` (order data), `sb_sheets.py` (circuit), `sb_symbols.py`,
   `sb_footprints.py`.
3. Run `tools/run-all.sh`. It stops with an error if any check fails.

`sb_check.py` holds the sentences of the record that describe connections outside its tables. If one of those sentences
changes, the check asks for the new one.

## Footprints

Thirteen are drawn here from the makers' land patterns. Seven are copies of KiCad's: the module, the USB-C receptacle, the
JST plug, 0603 and 1206 resistors, and the test pads. KiCad's own footprints for the ESD array, the amplifier, SOT-23
and the 1210 capacitor differ from the makers' drawings, so they are not used. KOA and Susumu give no land pattern in
the files of the library; there KiCad's pads were only checked for size around the part.

## Origin

The method and parts of the scripts come from an earlier board by the same owner. Resistor, capacitor, coil, LED, speaker,
MOSFET, connector, test point and power symbols, and the seven footprints above, are copies from the KiCad libraries
(CC-BY-SA 4.0 with the KiCad libraries exception).
