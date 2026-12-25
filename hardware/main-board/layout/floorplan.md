# Floor plan of the main board

Draft A, 25 December 2026. Drawing: `drawings/floorplan.pdf` (A3, print without scaling). Units and origin: `README.md`.
Every distance below is measured on the board file in `output/check-results.md`.

**Board: 90 x 178 mm, 1.55 mm thick, 4 layers.** A corner of 35 x 6 mm is cut away for the antenna. Reflow parts are on the
front only. Six M3 screws. About a third of the board stays empty, so nothing has to be squeezed.

## Where each block is, and why

| Block | Place | Reason |
|---|---|---|
| Display DS1 | Left, below J2, turned by 180° with the tail up | The tail runs straight into J2 without a fold. Contacts face the board, so panel pin n meets circuit 41 − n |
| J2, backlight resistors, Q1 | Top left | At the end of the tail. No part, pad or via lies under the tail or the panel |
| USB socket J1 | Top edge, x 48.3 | Between J2 and the antenna. The cable plug stays 15.7 mm away from the antenna |
| ESD array U6, damping R101, R102, C1 | Directly below J1 | Rules 3 and 10: a surge meets them first |
| Module U1 | Top right corner, antenna up | Espressif recommends this corner for a feed point on the right. The antenna lies in the cut-out |
| eFuse U2 | Below the USB input | Rule 1: C11 0.9 mm from pin IN; all setting parts around the chip |
| 3.3 V converter U3 | Directly below U2 | C2 sits between U2 OUT (1.6 mm) and U3 VIN (0.9 mm) and serves both. No extra 1 µF is needed |
| Amplifier U5, speaker connector J3 | Right side, y 52 to 62 | 46 mm from the antenna, speaker tracks under 9 mm |
| Keypad | Bottom, 18 mm grid | Centred on the board; 2.9 mm of case wall between display and first key row |
| U7, U8 and the key resistors | Right, above the keypad | Rule 10: keys, then ESD array, then resistor, then module |
| Test pads | All 40 on the back | See below |

**Test pads on the back.** With the case open at the back, or the board in a fixture with its front down, pins reach all pads
from one side, and the display and keys stay free. The pad of module pin 37 can only sit close to its pin there:
the antenna rule allows at most 2 mm of board beside the module. The programming row is 3V3 OUT, CHIP_PU, BOOT, GND, RXD,
TXD on a 2.54 mm grid, seen from the front.

**J3 on the back.** The connector with its plug is 9.8 mm high. The front has 6.5 mm. It is soldered by hand after the
reflow, like the keys.

**One rule is not met to the letter.** Rule 9 wants C15 and C16 at the module pins (GPIO1, GPIO2). Those pins are on the
outer long side, where only 1.8 mm of board is allowed. C15 and C16 sit below the module, about 20 mm of track away. They
hold 0.1 µF against a slow DC voltage, so the track only adds noise pickup, not a wrong level. Keep the tracks on layer 4
over ground.

## Heights over the front of the board

| What | Height |
|---|---|
| Key top, face | 10.0 ±0.4 |
| Case front, outer face | 8.5 (8 to 9 allowed: the key top stands 1 to 2 mm out) |
| Case front, inner face, 2 mm wall | 6.5 |
| Display, front face, with a 0.5 mm soft frame | 6.0 |
| Display, back | 3.6; its four pins end 2.2 over the board |
| Tail where it leaves the panel | about 5.1 |
| Tail where it enters J2 | about 0.85 |
| J1, highest part under the case front | 3.46 |
| Module | 3.25 |

The tail drops about 4.2 mm on its way. It is 30 ±0.5 mm long and the way along the board is 28.6 mm, which leaves
0.4 mm slack for the shortest tail and 1.4 mm for the longest. The two heights of the tail are measured in the makers' side views, not
given as numbers there: check them on the first display.

## What the case must respect

1. **Window** for the active area, 43.2 x 57.6 mm, at x 6.4 to 49.6, y 44.15 to 101.75. The panel is 50.0 x 69.2 mm.
   The case or a frame holds the panel; the board does not.
2. **Pocket** at least 1 mm deep in the inner face over x 8.5 to 47.5, y 20.75 to 30.75: parts up to 1.5 mm stand on the tail.
3. **Key openings** 12.2 +0.05/0 mm square, 18 mm grid, first key at (18, 114). Nothing may press on a key top.
4. **Nine plastic posts**, 6 mm wide, behind the keypad at x 27, 45, 63 and y 123, 141, 159. They take the key force. No metal:
   key pins are 2.8 mm away.
5. **Six M3 screws** at (5, 5), (85, 42), (5, 109.5), (85, 109.5), (5, 173), (85, 173). Free circle 7 mm for head and post.
6. **USB opening** at x 48.3, centre 1.73 mm over the board, at least 13.0 x 7.2 mm, so that the plug body (12.35 x 6.5 mm)
   can enter. The socket face is level with the upper board edge. A rib behind the board under J1 takes the push of the plug.
7. **No metal within 15 mm of the antenna**: x 55.2 to 103.2, y −15.25 to 20.75, and 15 mm to the front and to the back.
   This includes screws, inserts, metal paint, labels with foil and cables. Only plastic there.
8. **Speaker** behind the display, centre (45, 70.5), firing to the back: frame 66.5 x 66.5 mm, 32 mm deep, opening
   61 mm, four screws on a 75.5 mm circle. Fixed to the case back, 5 mm between magnet and board. It is 31 mm from the
   antenna. The whole case is then about 50 mm deep.
9. **J3** on the back at x 81 to 87, y 52 to 60 needs 9.8 mm for the plug, beside the speaker, plus room for the wires.
10. **Key pins** stand up to 2 mm out of the back.

## Open points for the owner

1. **Four layers.** No record decides this. It is needed for the solid ground plane and the USB pair.
2. **Speaker firing to the back.** This keeps the board at 90 mm and leaves room for the key posts. Firing to the front needs a board
   or case about 70 mm wider or longer. If the box stands on a counter, the back must not lie against a wall.
3. **Key holes.** The switch maker asks for ±0.05 mm, PCB Power publishes ±0.10 mm. Ask them before the order.
4. **Assembly size.** PCB Power's pages give 250 x 250 mm and 150 x 150 mm for 0.5 mm pitch. Ask them which is valid.

## Where the routing starts

1. Ground vias at every ground pin; layer 2 stays a solid plane without tracks.
2. USB pair on layer 1, 0.13 mm wide with 0.12 mm gap: J1, U6, down at x 48, then right to R20 and R19.
3. VBUS surface from J1 to R101, C1 and C11. Heat vias at both ends of the IN and OUT pads of U2.
4. 5V0 surface U2 OUT, C2, U3. Then the converter: BUCK_SW short, no via or track under L1, feedback away from it.
5. 5V0 and 3V3 as wide areas on layer 3 to U5, J2 and the module.
6. ILM, ITIMER, DVDT, OVLO and EN on layer 1 beside U2.
7. Speaker pair and AMP_SD_MODE, guarded by ground.
8. Display lines and key lines on layer 4, never under the tail with a via.
