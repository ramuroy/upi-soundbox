# Check of the reviewer's findings

25 Dec 2026, by the author of the design record, before the schematic was changed. Python 3, standard library.

| File | Shows |
|---|---|
| `enable-pin-and-failed-load-case.py`, `.txt` | Part A confirms SP-M1 and SP-m1: the EN pin and VBUS while a live 21 V charger is plugged in. **Part B is void:** its time step was too long for the circuit and the numbers ran away. Kept as a failed run |
| `load-release.py`, `.txt` | Part B done again with a stable model. It adds the capacitors on 5V0, which the review left out. Result: 2.2 nF at C13 can lock out a 5.5 V charger, so 4.7 nF was chosen |

The final numbers, with exact tolerances, are in `../../../design/budget/budget-output.txt`, section 2.
