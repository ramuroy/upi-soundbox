# Check of the case

Written by `check_case.py`. Lengths in mm.

**103 checks, 2 failed.**

## Input

| Check | Result | Limit | |
| --- | --- | --- | --- |
| board.json matches the layout: outline, holes, keys, display, socket, antenna, speaker connector | same | same | ok |
| board.json matches the layout: small parts, power light | same | same | ok |

## Parts

| Check | Result | Limit | |
| --- | --- | --- | --- |
| body: closed surface, pieces | closed, 1 | closed, 1 | ok |
| base: closed surface, pieces | closed, 1 | closed, 1 | ok |
| window: closed surface, pieces | closed, 1 | closed, 1 | ok |
| body on the printer bed | 97.6 x 209.8, 79.0 high | 214 x 214 | ok |
| base on the printer bed | 91.3 x 180.3, 65.6 high | 214 x 214 | ok |
| key-jig on the printer bed | 78.4 x 78.4, 6.4 high | 214 x 214 | ok |

## No part cuts into another (common volume in mm3)

| Check | Result | Limit | |
| --- | --- | --- | --- |
| body and base | 0.00 | at most 0.6 | ok |
| body and window | 0.00 | at most 0.6 | ok |
| base and window | 0.00 | at most 0.6 | ok |
| body and every bought part: plug, angled 127.2; | 127.23 | at most 0.6 each | **FAILED** |
| base and every bought part | 0.00 | at most 0.6 each | ok |
| window and every bought part | 0.00 | at most 0.6 each | ok |
| bought parts among each other | none | none | ok |

## Display

| Check | Result | Limit | |
| --- | --- | --- | --- |
| body over the active area, mm3 | 0.00 | at most 0.6 | ok |
| opening beyond the active area, sides | 1.30 | at least 1 | ok |
| opening beyond the active area, lower edge | 0.75 | at least 0.7 | ok |
| ledge that holds the panel, narrowest, panel 0.5 off centre | 1.50 | at least 1 | ok |
| panel moved by 0.6 sideways, still free of its stops, mm3 | 0.00 | at most 0.6 | ok |
| panel moved by 0.3 up or down, still free of its stops, mm3 | 0.29 | at most 0.6 | ok |
| panel pins to the board, all tolerances against us | 0.41 | at least 0.3 | ok |
| panel to the window | 3.30 | at least 3 | ok |
| slack of the shortest tail, panel in the middle | 0.73 | at least 0.4 | ok |
| slack of the shortest tail, panel at its lower stop | 0.33 | at least 0.2 | ok |
| body in the room of the tail and its parts, mm3 | 0.10 | at most 0.6 | ok |
| free height for the parts on the tail, up to the window | 7.50 |  | for information |

## Keys

| Check | Result | Limit | |
| --- | --- | --- | --- |
| key tops moved by 0.45 to every side, at rest and fully pressed, mm3 | 0.00 | at most 0.6 | ok |
| key top over the face, lowest key fully pressed | 0.10 | at least 0 | ok |
| key top over the face at rest (key maker: 1 to 2 nominal) | 1.00 | 1 to 2 | ok |
| switches to the inside of the face, tallest switch | 0.75 | at least 0.5 | ok |
| switches to the body, nominal | 0.92 | at least 0.5 | ok |
| key pins to the base and its posts | 2.19 | at least 1.2 | ok |
| posts and strut to the back of the board | 0.20 | 0.1 to 0.35 | ok |

## Board and its parts

| Check | Result | Limit | |
| --- | --- | --- | --- |
| board moved by 0.6 to every side inside the walls, mm3 | 0.17 | at most 0.6 | ok |
| J1 to the body | 1.76 | at least 0.5 | ok |
| J2 to the body | 2.50 | at least 0.5 | ok |
| U1 to the body | 1.45 | at least 0.5 | ok |
| small parts to the body | 0.96 | at least 0.5 | ok |
| tallest part under the face, J1, largest height, to the inside of the face | 1.24 | at least 1 | ok |
| J3 with its plug to body and base | 4.15 | at least 2 | ok |
| J3 with its plug to the speaker | 8.44 | at least 2 | ok |

## USB socket and cable

| Check | Result | Limit | |
| --- | --- | --- | --- |
| opening larger than the plug body, width and height | 1.00 | at least 0.65 | ok |
| straight plug body in the opening, to the body | 0.50 | at least 0.4 | ok |
| angled plug in the bay, to the body | 0.00 | at least 0.4 | **FAILED** |
| plug body reaches into the wall, so the wall carries side loads | 1.15 | at least 1 | ok |
| room for a straight plug body under the roof, along the plug | 26.15 |  | for information |
| strut behind the socket: force at which it buckles over the push of 20 N | 3.52 | at least 3 | ok |

## Speaker

| Check | Result | Limit | |
| --- | --- | --- | --- |
| speaker to the body | 2.05 | at least 2 | ok |
| magnet to the strut | 2.75 | at least 1.5 | ok |
| speaker to the board | 4.86 | at least 4 | ok |
| speaker to the key pins | 37.50 | at least 4 | ok |
| cone at full stroke to the grille | 4.90 | at least 3 | ok |

## Screws, one size: M3 x 6

| Check | Result | Limit | |
| --- | --- | --- | --- |
| screws and inserts | 12 and 12 |  | for information |
| board screw: thread in the insert | 4.45 | at least 3 | ok |
| base screw: thread in the insert | 3.60 | at least 3 | ok |
| speaker screw: thread in the insert | 2.50 | at least 2.4 | ok |
| board screw: tip to the end of its hole, thinnest board | 0.09 | at least 0.05 | ok |
| base screw: tip to the end of its hole | 1.40 | at least 1 | ok |
| speaker screw: tip to the end of its hole | 1.50 | at least 1 | ok |
| board screws to the base | 1.20 | at least 1 | ok |
| board screws to the key pins | 2.83 | at least 1.5 | ok |
| screw heads of the base over the table | 6.55 | at least 3 | ok |

## Antenna: 15 mm free of metal in every direction

| Check | Result | Limit | |
| --- | --- | --- | --- |
| J1 to the antenna | 17.43 | at least 15 | ok |
| J2 to the antenna | 29.46 | at least 15 | ok |
| J3 to the antenna | 46.58 | at least 15 | ok |
| panel to the antenna | 34.46 | at least 15 | ok |
| speaker to the antenna | 28.35 | at least 15 | ok |
| plug, straight to the antenna | 15.81 | at least 15 | ok |
| plug, angled to the antenna | 16.09 | at least 15 | ok |
| switch pins to the antenna | 101.20 | at least 15 | ok |
| screws, board to the antenna | 32.84 | at least 15 | ok |
| screws, base to the antenna | 60.91 | at least 15 | ok |
| screws, speaker to the antenna | 54.36 | at least 15 | ok |
| inserts, board to the antenna | 34.25 | at least 15 | ok |
| inserts, base to the antenna | 61.28 | at least 15 | ok |
| inserts, speaker to the antenna | 59.61 | at least 15 | ok |
| the cable, wherever it lies in the bay, to the antenna | 15.10 | at least 15 | ok |
| plastic of the body to the antenna, closest | 2.80 |  | for information |

## It can be put together

| Check | Result | Limit | |
| --- | --- | --- | --- |
| board with display and keys goes in (the last 6 mm straight), worst common volume on the way, mm3 | 0.00 | at most 0.6 | ok |
| the board slides forward by this much while it goes down 80 mm to come out | 20.00 |  | for information |
| base with speaker swings in around its front edge, worst common volume, mm3 | 0.24 | at most 0.6 | ok |
| the front edge holds the base without a screw: common volume when it is pulled down 2 mm, mm3 | 47.47 | at least 20 | ok |

## Wall thickness

| Check | Result | Limit | |
| --- | --- | --- | --- |
| body: thinnest wall, 136259 points | 2.40 | at least 2.37 | ok |
| body: rims around the keys (three lines of a 0.4 nozzle) | 1.20 | at least 1.15 | ok |
| body: tips of the board bosses, 0.6 high (the board allows 7 mm) | 1.50 | at least 1.15 | ok |
| base: thinnest wall, 147741 points | 2.40 | at least 2.37 | ok |

## Fields for labels (docs/research/india-compliance.md, sections 2 and 6)

| Check | Result | Limit | |
| --- | --- | --- | --- |
| front, blank: BHIM UPI logo | 39.5 x 10 | at least 6 high | ok |
| front, blank: logo of the payment provider | 39.5 x 10 | at least 6 high | ok |
| front, blank: Scan & Pay with any UPI app | 78 x 9.5 | at least 6 high | ok |
| underside | 52 x 32 | at least 50 x 30 | ok |
| underside: anything missing in the skin of the field, mm3 | 0.00 | at most 0.6 | ok |

## Printing: what hangs over by more than 45 degrees

| Check | Result | Limit | |
| --- | --- | --- | --- |
| body, face on the bed: window recess, needs support 1.9 high, hidden under the window | 5070 mm2 |  | for information |
| body, face on the bed: drip channels, bridges of 2.6 to 3 mm, no support | 1559 mm2 |  | for information |
| body, face on the bed: label fields, 0.4 deep, bridges of 10 mm, hidden under the labels | 1525 mm2 |  | for information |
| body, face on the bed: tie tunnel, top of the USB opening, ends of the vents: short bridges | 88 mm2 |  | for information |
| body, face on the bed: anything else, mm2 | 0.00 | at most 1 | ok |
| base, floor on the bed: marks for feet and label, 0.4 deep and 0.8 wide | 404 mm2 |  | for information |
| base, floor on the bed: screw head recesses, ring of 2 mm | 70 mm2 |  | for information |
| base, floor on the bed: anything else, mm2 | 0.00 | at most 0.5 | ok |

## Liquid from above

| Check | Result | Limit | |
| --- | --- | --- | --- |
| rear vents: straight ways in for drops that fall at 60 degrees to the counter or steeper | 0.0 % | 0 % | ok |
| USB socket, no cable in: straight ways in for drops that fall at 60 degrees to the counter or steeper | 0.0 % | 0 % | ok |
| rear vents: straight ways in for drops that fall at 45 degrees to the counter or steeper | 0.0 % | 0 % | ok |
| USB socket, no cable in: straight ways in for drops that fall at 45 degrees to the counter or steeper | 0.0 % | 0 % | ok |
| rear vents: straight ways in for drops that fall at 30 degrees to the counter or steeper | 1.4 % |  | for information |
| USB socket, no cable in: straight ways in for drops that fall at 30 degrees to the counter or steeper | 0.0 % |  | for information |
| fall of the drip channels, degrees | 20.00 | at least 15 | ok |
| depth of the drip channels | 1.90 | at least 1.5 | ok |

## Size and weight

| Check | Result | Limit | |
| --- | --- | --- | --- |
| outside, width x depth x height | 98 x 198 x 93 |  | for information |
| height of the front edge of the face over the counter | 21.76 |  | for information |
| weight, g: body, base, all together (board 60, keys 25, panel 20: assumed) | 156, 88, 564 |  | for information |
| force on the lowest key row that would tip the terminal forwards, N (a key needs 2) | 61.58 | at least 20 | ok |

## Heat

| Check | Result | Limit | |
| --- | --- | --- | --- |
| cooling surface without the underside, cm2 | 481 |  | for information |
| vents: out at the rear, in through the floor, cm2 | 0.6, 3.7 |  | for information |
| air inside with 3 W in a room of 45 C, vents open, degrees C | 63.13 | at most 70 | ok |
| the same with every vent blocked, degrees C | 64.33 | at most 70 | ok |

## Sound

| Check | Result | Limit | |
| --- | --- | --- | --- |
| air behind the speaker, litres | 0.55 | at least 0.5 | ok |
| resonance in this volume, Hz | 310.60 | at most 320 | ok |
| Q of the speaker in this volume (without the damping of the vents) | 1.59 |  | for information |
| open area of the grille, share of the cone area | 0.65 | at least 0.6 | ok |
| open area of the grille, cm2; share of its circle | 14.2; 50 % |  | for information |
| slots of the grille and the vents, holes of the drains (a finger is 12) | 3.00 | at most 3 | ok |
| way out under the case: gap over the counter times the edge of the grille, share of the cone area | 0.65 | at least 0.6 | ok |

## View

| Check | Result | Limit | |
| --- | --- | --- | --- |
| shopkeeper, eyes 600 over and 450 in front of the display: degrees off the straight view | 16.87 |  | for information |
| customer, phone 300 over and 150 behind the display: degrees off the straight view | 46.57 |  | for information |
