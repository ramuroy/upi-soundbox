# Assembly

Do sections 1 to 3. Then do `first-power.md`. Then come back for sections 4 to 8.

## 1. Check the parts before you solder

Buy only from the maker or a distributor the maker names. Most wrong parts are honest mix-ups, so check every reel and bag.

1. Compare the full part number on each bag with `../schematic/output/bom.csv`. Every letter counts.
2. Look at the parts below with the magnifier.
3. Reject the part if one point is wrong. Do not "try it".

| Part | A good one shows | A wrong one |
|---|---|---|
| DS1 | The label on the back ends in `_Rev1B` (rev11 drawing, `newhaven-NHD-2.8-240320AF-CSXP-F-rev11.pdf` p.4) | `_Rev1A` or no ending: older panel, pins 6, 32 and 33 differ. Do not fit it |
| U1 | The bag says ESP32-S3-WROOM-1-**N16**. Antenna drawn on the board of the module | A small round antenna socket: that is a WROOM-1U. N8, N4 or R in the number: other memory |
| U2 | Marking 2KSH (`ti-TPS2597-SLVSGG5D.pdf` p.47) | Any other code: another member of the family, for example one that retries after a trip |
| U3 | Marking T10C (`ti-TPS629210-SLVSGE0B.pdf` p.44) | Any other code |
| U4 | Marking 929A (`ti-TLV803E-TLV809E-TLV810E-SLVSES2J.pdf` p.31) | Another code can be a part with other pins in the same package. It holds the module in reset for ever |
| U5 | Marking +AKK (`adi-MAX98357A-MAX98357B-rev16.pdf` p.34) | The B type reads another data format: only noise |
| U6, U7, U8 | Marking BLG, BRG or DQA (`ti-TPDxE05U06-SLVSBO7O.pdf` p.37) | Any other code |
| Q1 | Marking starts with X0 (`aos-AO3400A-marking-PD-00659-revC.pdf` p.1) | Any other start |
| SW1 to SW16 | Square raised plunger, 3.8 mm, and **five** legs | Four legs: B3W-4050, no ground leg. Flat round top: the key tops do not fit |
| LS1 | About 7 Ω between its tabs | 3 to 4 Ω: the 4 Ω version, article 2011. It overloads the amplifier |
| J2 | 54132-4062. Contacts on the lower side, the side of the board | Contacts on top: the display stays dark |

Signs of a counterfeit: blurred or freshly sanded marking, two different fonts on one reel, scratched or re-tinned legs, a
price far under the others. An electric test is worth more than a look: rows THR-01 to THR-04, RST-01 and FLS-02 prove U2, U4
and the size of the memory in U1.

**Resistors and capacitors.** Chip capacitors carry no marking. Keep every part in its labelled tape until you place it.

1. Take one resistor out of each tape.
2. Measure it. Hold it with tweezers on a dry surface, not in your fingers.
3. Compare it with the value in `bom.csv`. It must be within 3 %. A hand-held meter cannot see the 0.1 % of R11, R12, R13 and
   R14, but it finds a wrong tape.
4. If your meter measures capacitance, do the same with C12, C13, C14 and C17. 4.7 nF and 10 nF look the same.

| ID | What | Where | Expect | Limits |
|---|---|---|---|---|
| ASM-01 | Display label ends in _Rev1B | DS1 | yes | yes |

**Moisture.** The module may lie open for 168 hours, no more (module datasheet `espressif-ESP32-S3-WROOM-1_WROOM-1U-v1.8.pdf` p.47).
Write the time on the bag when you open it. After that it must be baked as its bag says. U2 may lie open for one year
(marking page, p.47).

## 2. Reflow

Everything goes through the oven **once**, except SW1 to SW16, J3, DS1 and LS1. All reflow parts are on the front.

1. Run the profile once with an empty board, or a scrap board of the same size. Put one thermocouple where U1 will sit and
   one at J2.
2. Change the profile until both points meet the table.
3. Print paste: lead-free, Sn-Ag-Cu (SAC305), no-clean flux. No paste on the test pads and none in the holes.
4. Check the paste at J2, U2, U6, U7 and U8 with the magnifier. Wipe and print again if two pads touch.
5. Place the parts. Check pin 1 of U1 to U8 and the direction of D1 against the pictures in `../layout/drawings/`.
6. Reflow. Do not touch or shake the board until it is under 100 °C.

| Phase | Temperature | Time |
|---|---|---|
| Warm up | 25 to 150 °C, 1 to 3 °C per second | |
| Preheat | 150 to 200 °C | 60 to 120 s |
| Melt | over 217 °C | 60 to 90 s |
| Peak | 240 to 245 °C at the module and at J2 | peak time 30 to 70 s |
| Cool | 1 to 5 °C per second | |

From p.47 of the module datasheet. The peak is narrower here than there: J2 allows 245 ±5 °C.

| ID | What | Where | Expect | Limits |
|---|---|---|---|---|
| ASM-02 | Highest temperature | U1, thermocouple | 240 to 245 | 240 to 245 °C |
| ASM-03 | Time above 217 °C | U1, thermocouple | 60 to 90 | 60 to 90 s |

Never put the module through the oven a second time. Repair single parts with the iron or with hot air, away from U1.
Do not wash the board. Do not use an ultrasonic bath: it can break the crystal in the module (p.48).

## 3. Look before you measure

Use the magnifier. Go through the list in this order.

1. U1 lies flat. Every edge pad has a shining slope of solder. No ball between two pads.
2. J1: no bridge between its small pads. The four shell legs are soldered.
3. J2: no bridge, all 40 legs down. Its two fitting nails are soldered. The slider moves.
4. U2, U3, U5, U6, U7, U8: straight, flat, pin 1 at the mark. Their pads are partly hidden. Only the measurements prove them.
5. U4 and Q1: three legs soldered each.
6. D1: its cathode faces ground.
7. C1, C2, C3, C4, C5: no crack, no lifted end. These are the large ones, and a cracked one can become a short.
8. R3, R4, R5, R11, R12, C13 and C17 around U2: none missing, none standing on end. If R12 is open, U2 never switches on. If
   R11 is open, the over-voltage protection is gone.
9. Back: no paste or solder on the test pads.

Now do `first-power.md`.

## 4. Key switches

Tools: iron at 350 °C, chisel tip, no-clean solder wire. The limit is **3 seconds** per leg, and at most two times per leg with
5 minutes between (`aratas-omron-tactile-switch-safety-precautions-A205-E1-07.pdf` p.1 and p.2).

1. Disconnect everything from the board.
2. Push SW1 in from the front until its body touches the board. Its two plastic pegs guide it. Do not force it.
3. Hold it down. Solder one leg on the back.
4. Look from the side. If it is not flat, wait 5 minutes. Then heat this leg once more and press.
5. Solder the other legs, the ground leg last. The ground plane takes heat. If the solder does not flow in 3 seconds, stop, let
   it cool, and use a wider tip. Do not go hotter.
6. Press the plunger ten times. It must click every time.
7. Hold the plunger down. Measure from terminal 1 to terminal 3 of the switch. Touch the test leads together first and
   subtract that value.
8. If SW1 passes, solder SW2 to SW16 the same way. Measure each one.
9. Cut nothing. The legs may stand 2 mm out of the back.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ASM-04 | Flat, clicks | SW1 to SW16 | yes | yes | Stuck or soft: flux or heat got in. Replace the switch |
| ASM-05 | Contact while pressed | SW1 to SW16, terminals 1 and 3 | under 0.2 | at most 1 Ω | Cold joint, or a contact damaged by heat |

If two of the first four switches fail, stop. The holes or the method are wrong, not the switches.

## 5. Speaker socket J3

J3 goes in after the switches, because it stands on the **back**.

1. Put J3 in from the back. Compare its pin 1 with the print on the board: J3.1 (SPK_P), J3.2 (SPK_N).
2. Solder on the front: 350 °C, 3 seconds per leg.

## 6. Speaker lead

1. Take two stranded wires, AWG 28 to 22, 20 cm. Shorter is better. No silicone insulation: silicone vapour harms the
   switches (Omron precautions sheet p.1).
2. Twist them.
3. Solder them to the tabs of LS1. Be quick.
4. Crimp a contact SXH-001T-P0.6 on each other end. Pull at each wire. It must not slip.
5. Push the contacts into the plug XHP-2 until they lock: the + tab to pin 1, the other tab to pin 2.
6. Measure at the plug.
7. Do not plug it in yet. `functional-test.md` says when.

| ID | What | Where | Expect | Limits | If it is wrong |
|---|---|---|---|---|---|
| ASM-06 | Speaker through its lead | LS1, at the plug | TYP 7.2 | 5.8 to 8.6 Ω | 3 to 4: wrong speaker. Open: crimp or joint |

## 7. Display cable

J2's slider lasts **20 cycles** (`molex-54132-PS-54132-061-revD.pdf` p.3). Count them in the record. Plan to plug the display in
once and leave it.

1. Switch everything off. Unplug the USB cable and the bench supply. Wait 5 seconds.
2. Lay the board on a soft insulating mat, front up.
3. Put a sheet of insulating foam, about 3.5 mm, on the board where the panel will lie. The panel has a metal back and four pins. They
   must not touch the board.
4. Pull the slider of J2 out about as far as it goes easily. Pull at **both ends together**, with your fingernails. No tweezers.
   Never lift it upwards.
5. Hold the panel with its picture side up. The tail points at J2. The contacts of the tail face the board. There is no fold.
6. Push the tail in flat and straight until it stops. All contacts vanish evenly on both sides.
7. Push the slider in, both ends together.
8. Look from above: the edge of the tail is parallel to J2. If not, open it and begin again at step 4.
9. Let the tail drop in a soft curve. Do not bend it at the edge of J2, and never pull at it.
10. Measure RES-02 and RES-03 again. Both must be as before. A cable one pin aside can short 5V0 to ground.

Panel pin 1 meets J2 circuit 40, panel pin 40 meets circuit 1. A fold in the tail would turn this round, so there is none.

## 8. Key tops

1. Press each key top straight down on its plunger with a finger until it stops.
2. Colours: SW4 yellow (Clear), SW8 red (Cancel), SW16 green (Enter), all others black.
3. Press each key. It must click and come back by itself.

The key tops are plain. The design record does not say how the digits get on them. Until that is decided, use small stickers.

## 9. Case

A case is being designed in `../../../case/`. None has been printed or fitted yet, so there are no steps for it here. For the tests in
these files the board stands open on insulating spacers, 10 mm or more, on the six screw holes. Use plastic screws beside the
antenna.

Before you close any case, compare it with the list in `../layout/floorplan.md`, "What the case must respect". The points that matter most
here:

- No metal within 15 mm of the antenna, on all sides.
- A window of 43.2 x 57.6 mm. The case holds the panel, the board does not.
- The speaker sits behind the board, on the case back: opening 61 mm, four screws on a 75.5 mm circle, 32 mm deep. It covers many
  test pads. Close the case only when all measurements are done.
- Nothing may press on a key while the case is closed. A key held for 10 seconds counts as stuck.
- No silicone, no glue that gives off vapour near the switches.
