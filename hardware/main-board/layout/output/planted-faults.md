# Planted faults

Written by `tools/lay_faults.py`. Each fault was put into a scratch copy of the board, one at a time.

| Fault | Found | Failed checks |
| --- | --- | --- |
| none | nothing, as it should be | 0 |
| input capacitor C11 4 mm away from the eFuse | yes | 2, first the expected one: C11 to pin IN |
| ILM resistor and DVDT capacitor swapped | yes | 1, first the expected one: R3 to pin ILM |
| buck input capacitor turned round | yes | 2, first the expected one: C2 to pin OUT |
| C3 turned round, ground far from U3 | yes | 2, first the expected one: C3 ground |
| feedback divider beside the switch node | yes | 1, first the expected one: FB parts away from BUCK_SW |
| USB socket 2 mm nearer to the module | yes | 3, first the expected one: antenna to cable plug |
| module turned, antenna over the board | yes | 26, first the expected one: antenna points to the top edge |
| module 3 mm lower, antenna over the board | yes | 14, first the expected one: antenna clear of the board |
| J2 turned round, contacts in the wrong order | yes | 9, first the expected one: panel pin n over circuit 41 - n |
| resistor under the display | yes | 1, first the expected one: parts and front pads under the display |
| test pad on the front under the tail | yes | 3, first the expected one: parts and front pads under the tail |
| speaker connector on the front, plug too high | yes | 3, first the expected one: highest part on the front |
| reflow part on the back | yes | 2, first the expected one: reflow parts on the back |
| two parts in one place | yes | 2, first the expected one: courtyards do not overlap |
| 1210 capacitor 2 mm from the edge | yes | 5, first the expected one: rule 14: C4 to board edge |
| ESD array behind the series resistors | yes | 2, first the expected one: U7 between the keys and the series resistors |
| one key 0.5 mm off the grid | yes | 1, first the expected one: keys on the 18 mm grid |
| U0TXD pad far from the module pin | yes | 5, first the expected one: pad U0TXD to its module pin |
| two programming pads swapped | yes | 3, first the expected one: programming row: nets |
| one pad on the wrong net | yes | 1, first the expected one: net of every pad |
| one part missing | yes | 1, first the expected one: every netlist part once |
| via under the coil of L1 | yes | 1, first the expected one: design rule check |
| via under the display tail | yes | 3, first the expected one: vias under the wide part of the tail |
| via in a screw circle | yes | 1, first the expected one: design rule check |
| one track missing | yes | 1, first the expected one: design rule check |
| ground track 0.1 mm beside LED_K1 | yes | 1, first the expected one: design rule check |
| part moved 0.3 mm after its copper was drawn | yes | 2, first the expected one: pads of every net where they were |
| copper of VBUS on layer 3 pinched to about 2 mm | yes | 1, first the expected one: J1 to U2: narrowest place |
| copper of 5V0 to the amplifier pinched | yes | 1, first the expected one: U2 to the amplifier: narrowest place |
| upper vias at pin IN of U2 missing | yes | 5, first the expected one: pin IN of U2, both ends: vias |
| speaker track 0.3 mm wide | yes | 1, first the expected one: SPK_P: track thinner |
| signal track 0.15 mm wide | yes | 1, first the expected one: no track thinner |
| signal on layer 2, across the USB pair | yes | 4, first the expected one: USB pair: open area in layer 2 |
| the plane cut under the display bus | yes | 4, first the expected one: display clock: open area in layer 2 |
| signal on layer 3 | yes | 1, first the expected one: layer 3 carries only supplies |
| USB line with a layer change | yes | 1, first the expected one: layer changes and other layers |
| via in a solder pad | yes | 1, first the expected one: vias in or against a pad |
| vias without solder mask | yes | 1, first the expected one: vias covered with solder mask |
| no ground via near LCD_CS | yes | 2, first the expected one: signal via to the next ground via |
| no stitching in the lower left corner | yes | 1, first the expected one: ground copper to the next ground via |
| track on the back under a case post | yes | 1, first the expected one: tracks and vias on the back under the case posts |
| track in the antenna area | yes | 1, first the expected one: copper inside the antenna area |
| print over a pad | yes | 1, first the expected one: ink on a pad, front |
| track with a sharp corner | yes | 1, first the expected one: corners sharper than 90 |
| files: one plated hole missing | yes | 1, first the expected one: holes, plated |
| files: layers 2 and 3 swapped | yes | 3, first the expected one: files, each with its own function |
| files: outline 1 mm too long | yes | 1, first the expected one: outline: size |
| files: one copper area missing on layer 3 | yes | 1, first the expected one: layer-3-supplies.gbr: copper area |
| files: C9 missing in the placement file | yes | 1, first the expected one: parts in the placement file |
| files: wrong quantity of 100 kOhm | yes | 1, first the expected one: quantities equal |
| files: the order notes name a folder of this computer | yes | 1, first the expected one: files that name a folder |

51 faults, 0 missed.
