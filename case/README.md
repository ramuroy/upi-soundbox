# Case of the UPI sound box

A wedge-shaped counter unit for a 3D printer: two printed parts, one laser-cut window, 12 screws of one size.
**State: first version, on paper. Nothing is printed. Two checks fail (one cause: cable plugs with an angled body, see
[Open points](#open-points)).**

![The terminal on the counter](pictures/hero.png)

| | |
| --- | --- |
| Outside | about 98 x 198 x 93 mm (width, depth, height), front edge 22 mm high, face tilted by 20 degrees |
| Parts | body, base, window; a jig for engraving the key tops |
| Material | PETG for the prototype; ASA for hot places. **Not PLA** |
| Screws | 12 x M3 x 6 flanged button head, 12 brass heat-set inserts |
| Board | from `hardware/main-board/layout/`, read by script |

More pictures: [customer side](pictures/customer.png), [top](pictures/top.png), [side](pictures/side.png),
[underside](pictures/underside.png), [exploded](pictures/exploded.png), [lengthwise section](pictures/section-length.png),
[section through the keys](pictures/section-keypad.png), [section through the speaker](pictures/section-speaker.png),
[cable bay](pictures/bay.png).

## Files

| File | What it is |
| --- | --- |
| `soundbox_case.py` | The model. All dimensions are named parameters at the top |
| `board_input.py`, `board.json` | Takes outline, holes, keys, display, socket, antenna and part heights from the board layout |
| `check_case.py` | Proves by computation that everything fits. Writes `output/check-results.md` |
| `render_case.py` | Pictures |
| `output/*.step`, `*.stl` | Each part, already turned for printing |
| `output/window.dxf`, `window-print.svg` | Outline and black print of the window |
| `output/key-tops.svg` | Engraving of the 16 key tops, 1:1, fits the jig |

## Start on another computer

Needs Python 3.12 and the font DejaVu Sans (key legends). Tested on Linux with the versions in `requirements.txt`
(CadQuery 2.8.0). In this folder:

```
python3.12 -m venv .venv
.venv/bin/pip install -r requirements.txt

.venv/bin/python board_input.py        # read the board (needed after every change of the layout)
.venv/bin/python soundbox_case.py      # build, about 1 minute
.venv/bin/python check_case.py         # check, about 5 minutes on a busy computer
.venv/bin/python render_case.py        # pictures, about 4 minutes; --draft is quicker
```

- `board_input.py --check` tells whether the board has changed since `board.json` was written.
- Messages from Fontconfig do no harm.
- `check_case.py --prove` plants seven faults to show that the checks find them. **It has not been run yet.**

## Done and not done

**Done:** model, board import, exports, 103 checks (101 pass, 2 fail), pictures, label fields, key legends, this text.

**Not done:** a test print; the proof run of the checks; slicing (so there is no reliable print time); the change for angled plugs.

## Open points

1. **Cable plugs with an angled body do not go in fully.** The wall of the cable bay lies 0.6 to 3.0 mm behind the board
   edge. A plug body that is taller than the 7.5 mm opening meets it 1.15 mm too early. A straight plug fits: 12.35 x 6.5 mm body, 26 mm of room
   under the roof. But the holder for the cable tie sits below the socket, where only an angled plug leads the cable. So a straight
   plug has **no good strain relief yet**. Proposal: make the opening 18 mm tall, down to just above the tie holder, then check
   drops and side loads again.
2. **Radio range is not proven.** No metal is within 15 mm of the antenna. Plastic is closer than the 15 mm that Espressif advises
   for a housing. Measure the range with the printed case.
3. **The hold of the inserts and the fit of keys and window** need a small test print first.
4. **The material of the key tops is not stated** by the maker. Engrave one and rub it before doing all 16.
5. **The brand rules may change the front.** The payment provider must get the front approved
   ([rules](../docs/research/india-compliance.md)).
6. **The speaker may sound boomy:** its resonance in the case lies at about 311 Hz with a Q of 1.6 (computed, without the damping of
   the vents). Listen first. If needed, damp it in the firmware or with some polyester wadding, never with silicone foam.
7. **Not from a data sheet, from memory or a search result only:** screw head 6.9 x 1.65 mm (ISO 7380-2), foam tape 0.4 mm, hole of
   4.0 mm for M3 inserts, size of the feet, softening temperatures of the plastics, weights of board, keys and panel, size of the angled plug.

### Provisional

- The case was built from the finished routing of 25 December 2026. If the board changes, `check_case.py` reports "changed", and the first
  three commands above must run again.
- Heat: 3 W is the upper estimate of the project, not a measurement.

### Next steps, in this order

1. Run `board_input.py --check`. Build and check again if the board has moved.
2. Solve open point 1 and get to zero failed checks. Then run `check_case.py --prove`.
3. Print a test piece: one key hole with its rim, one insert boss, one corner of the window recess.
4. Print body and base. Fit the bare board, the display and one key top.
5. Measure: temperature inside at full load, Wi-Fi range, loudness, water running over the keys (without electronics).
6. Change the parameters, then order the window and engrave the keys.

### Wishes for the board (none blocks the case)

- **Move the keypad 4.5 to 5 mm away from the display.** Only 2.9 mm lie between them now, which leaves a 1.7 mm drip channel under
  the window. The board would grow to 183 mm. The case would then be close to the limit of a 220 mm printer.
- **Lower board corners with 6 mm radius instead of 2 mm.** The front corners of the case could then be rounder.
- **Keep parts, vias and open copper away from under the display.** The case holds the panel lower than the floor plan
  (back at 1.8 mm over the board instead of 3.6). Its pins end about 0.8 mm over the board, 0.4 mm in the worst case.

## Decisions and why

| Decision | Reason |
| --- | --- |
| Face tilted by 20 degrees | Shopkeeper and customer share one display. The shopkeeper looks at it about 17 degrees off the straight view, the customer's phone about 47. The panel allows 80. Liquid runs off, and the 32 mm deep speaker fits under the board while the front edge stays low |
| Two printed parts, window from sheet | Few parts. Printed plastic is not clear, and a scratched window can be replaced |
| Every key stands on its own island: rim 1.2 mm, channels 1.9 mm deep around it | Tea runs down the channels and off the front edge, not into the switches |
| Speaker in the base, firing down through slots; case on 7.6 mm feet | Neither a wall nor the counter closes it. Liquid cannot fall in. Slots of 3 mm keep fingers out |
| No separate speaker chamber | The speaker needs little air (Vas 0.3 l). The whole inside gives 0.55 l and costs no part |
| Heat-set inserts, not screws into plastic | The base is opened for service. Threads in printed plastic wear out |
| Base hooks in at the front, two screws at the rear | Two screws open the unit. All test pads and the row of programming pads are then free while the board stays in the body |
| Nine posts under the keypad, a strut behind the USB socket | Key force and the push of the plug (up to 20 N) go into the base, not into the solder joints |
| The case holds the display, on a foam frame | The board carries no load from the glass. The short display cable keeps its slack |
| Vents small and high under the roof edge | Longer slots let drops in at a slant. The unit stays under 70 degrees C even with every vent closed |
| PETG, not PLA | In a shop at 45 degrees C the air inside reaches about 63 to 64 degrees C with 3 W (computed). PLA softens at about 60, PETG at about 80, ASA at about 100 |
| Key legends engraved by laser and filled with paint | See below |
| No lettering in the case | The brand rules ask for a front that can be changed |

### Key legends

The key tops come plain. There is no room on the case: only 5 mm lie between two keys, and the drip channels need them.
**Recommended:** engrave the tops, fill with paint, wipe off. The legend lies below the surface, so fingers do not wear it away.
Put the 16 tops into `key-jig.stl`, cut corner at key 1, and use the layer "engrave" of `key-tops.svg`. The order follows `KEY_MAP` in
`firmware/components/keypad/src/sb_keypad.c`:

| | | | |
| --- | --- | --- | --- |
| 1 | 2 | 3 | CLR (yellow) |
| 4 | 5 | 6 | X, cancel (red) |
| 7 | 8 | 9 | MENU |
| . | 0 | RPT, repeat | OK, enter (green) |

Not chosen: stickers (edges lift when wiped), two-colour printed tops (small letters come out rough, and the fit on the switch
must be found by trial).

### Labels

The case has shallow blank fields, 0.4 mm deep. No logo is in this repository.

| Field | Size, mm | For |
| --- | --- | --- |
| Roof edge, left (as the shopkeeper sees it) | 39.5 x 10 | BHIM UPI logo |
| Roof edge, right | 39.5 x 10 | Logo of the payment provider |
| Roof edge, behind both | 78 x 9.5 | "Scan & Pay with any UPI app" |
| Underside, smooth | 52 x 32 | Maker, model, serial number, "5 V DC", date |

- The front labels face the customer.
- **No metal foil and no metallic ink on any front label:** the antenna is right below.
- No second QR code on the front. A support code goes underneath.
- Units for sale: new plastic, not recycled filament. Ask the test lab for the flame rating; the rating of the filament does not
  prove that of a printed part.

## Print

| | Body | Base | Key jig |
| --- | --- | --- | --- |
| On the bed | face down | floor down | as it is |
| Size, mm | 97.6 x 209.8, 79 high | 91 x 180, 66 high | 78 x 78, 6 high |
| Support | only in the window recess, 1.9 mm high, later hidden | none | none |
| Plastic | about 155 g | about 88 g | about 36 g |

- Nozzle 0.4 mm, layers 0.2 mm, at least 6 wall lines, so that the walls print solid.
- The body needs nearly the whole length of a 220 mm bed. Check clips and skirt first.
- Smooth bed: it makes the face of the case and the label area.
- Window: 1.5 mm polycarbonate with a hard coat, cut after `window.dxf`, printed black on the back after `window-print.svg`.

## Put it together

**No silicone anywhere inside:** no silicone sealant, grease, pads, silicone tape or silicone wire. Its vapour stops switch contacts.
Remove tape liners outside the case.

1. Melt the inserts in: 6 in the board bosses, 2 in the rear bosses of the body, 4 in the speaker pad.
2. Stick the window into its recess with acrylic foam tape. Remove the support first.
3. Put the foam frame and the display into the body. Plug the display into the board, then lay the board in, keys through their holes.
   The end of the way goes straight in.
4. Six screws hold the board.
5. Screw the speaker to the base, front down, four screws. Plug it into J3.
6. Hook the base in at the front, swing it up, two screws at the rear. Stick on the four feet.

To open it: two screws, unhook the base, pull the plug at J3. No glue holds the board.

## Tolerances

| Place | Room | Covers |
| --- | --- | --- |
| Display to its stops | 0.8 mm at the sides, 0.4 mm above and below | glass +-0.2, tail off centre by up to 0.5 |
| Display pins to the board | 0.4 mm in the worst case | pin +-0.2, panel +-0.2 |
| Key top to its hole | 0.5 mm all round | top +-0.15, printer. The maker's 12.2 +0.05 cannot be printed |
| Key top over the face | 1 mm at rest, 0.1 mm for the lowest top fully pressed | height +-0.4, travel 0.3 +0.2 |
| Plug body to the opening | 0.5 mm all round | |
| Board to the walls | 1.0 mm at the sides, 0.6 mm at the socket | |
| Posts and strut to the board | 0.2 and 0.3 mm | |
| Base to body | 0.35 mm all round | |
| Insert holes | 4.0 mm, 0 to +0.1 | |

## Dimensions and their sources

Files are in `hardware/main-board/datasheets/` unless another place is named. Positions on the board come from
`hardware/main-board/layout/output/mechanics.json`.

| Dimension | Source |
| --- | --- |
| Display: panel 50.0 x 69.2 x 2.39, pins 1.0, picture 43.2 x 57.6, tail 30 +-0.5 | `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` p. 4 |
| Display: viewing angle 80 degrees typical, up to 70 degrees C | same, p. 7 |
| Key top: 12 +-0.15 square, 10.0 +-0.4 over the board, 1 to 2 out of the panel | `aratas-omron-B32-A077-E1-08.pdf` p. 3 |
| Switch: body 12 x 12 x 3.55, pins 3.5 below | `aratas-omron-B3W-A075-E1-08.pdf` p. 5 |
| Switch: travel 0.3 +0.2, 1.96 N, up to 70 degrees C | same, p. 2 |
| No silicone near switches | `aratas-omron-tactile-switch-safety-precautions-A205-E1-07.pdf` p. 1 |
| Speaker: 66.5 square, 32 deep, holes on 75.5, magnet 60, cone travel 1.5 | `visaton-FRS-7-2011-2012.pdf` p. 1 |
| Speaker: 250 Hz, Qts 1.28, Vas 0.3 l, cone 22 cm2 | Visaton sheet for article 2012 of 11.08.2017, copy at `static.rapidonline.com/pdf/35-2911_v2.pdf`. Not in the repository |
| USB socket: axis 1.73 over the board, plug height up to 6.5, plug body 1.85 from the socket, 5 to 20 N | `gct-USB4105-drawing-revB4.pdf` p. 1 |
| Plug width 12.35 | USB Type-C specification, as quoted in the board layout |
| Display connector: 2.0 +0.2 high | `molex-54132-4062-SD-54132-064-revG.pdf` |
| Radio module: 18 x 25.5 x 3.1 | `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` p. 42 |
| Antenna: 15 mm free in every direction | `espressif-ESP32-S3-hardware-design-guidelines-master-2026-12-14.pdf` p. 33 |
| Feet: 20.6 square, 7.6 high, polyurethane | 3M SJ5023, product page, through a search result |
| Labels and front | `docs/research/india-compliance.md`, sections 2 and 6 |
