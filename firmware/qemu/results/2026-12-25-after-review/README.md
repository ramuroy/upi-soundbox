# Emulator runs after the robustness and security reviews

25 December 2026. The firmware in QEMU against the backend with its mock gateway, both as they were in the
tree on that day. The mock gateway is a test gateway, so every payment is marked "TEST".

| Folder | Firmware | Result |
|---|---|---|
| `final-sale`, `final-weak-supply`, `final-clock` | The final state of the day | PASS |
| `sale`, `impostors`, `efuse`, `release-store`, `setup`, `update` | The state before the last change | PASS |
| `failed/` | Earlier states | Failed, with the reasons in its `README.md` |

The last change touched one thing in the firmware: which of two notices about the same payment is on the
screen when it could not be played (`components/sale`). That is why `impostors`, `efuse`, `release-store`,
`setup` and `update` were not run again. The certificates of the test authority were also made anew.

`clock` ran without a network (`unshare -rn`); the others could reach the internet, and so an NTP
server.

Each folder has a `summary.txt` with the command, the version of the emulator and the checksum of the
firmware, and the complete log of the device.

**No run exists for:** a sale that closes as "Not confirmed" (the runner cannot yet make the mock gateway
fail to answer), a flash write during a real dip of the supply, and everything the emulator does not have:
Wi-Fi, the display, the amplifier, the keypad matrix and the CC pins.

`host-tests.txt` has the output of the host tests, `fault-injection.txt` that of the deliberate faults.
