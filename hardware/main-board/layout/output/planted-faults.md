# Planted faults

Written by `tools/lay_faults.py`. Each fault was put into a scratch copy of the board, one at a time.

| Fault | Found | Failed checks |
| --- | --- | --- |
| none | nothing, as it should be | 0 |
| input capacitor C11 4 mm away from the eFuse | yes | 3, first the expected one: C11 to pin IN |
| ILM resistor and DVDT capacitor swapped | yes | 1, first the expected one: R3 to pin ILM |
| buck input capacitor turned round | yes | 2, first the expected one: C2 to pin OUT |
| C3 turned round, ground far from U3 | yes | 2, first the expected one: C3 ground |
| feedback divider beside the switch node | yes | 1, first the expected one: FB parts away from BUCK_SW |
| USB socket 2 mm nearer to the module | yes | 3, first the expected one: antenna to cable plug |
| module turned, antenna over the board | yes | 28, first the expected one: antenna points to the top edge |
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

24 faults, 0 missed.
