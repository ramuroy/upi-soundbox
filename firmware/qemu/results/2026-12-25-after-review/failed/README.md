# Failed runs before the final ones

Kept as they are. Each one led to a change, in the firmware, the build or the scenario.

| Folder | What failed | Reason | Change |
|---|---|---|---|
| `1-old-configuration` | `sale`: no connection at all | The build folder still had the configuration from before the new certificate option in `sdkconfig.defaults`. The firmware refused every connection, as it must | `build.sh` makes a new configuration when a default file is newer; `sb_trust.c` does not compile without the option |
| `2-test-payment-sounded-real` | `sale` passed. `weak-supply` expected silence after switching off and on, and the device announced again | The device was right: switching on without a dip before it gives the sound a new chance. But the log also shows `ANNOUNCE ... 4 clips` without `(TEST)` after a restart: payments that waited came before `ready`, which says that the gateway is a test one | Nothing is announced before the first `ready` after a start. The scenario was corrected, and now checks the mark |
| `3-enter-came-too-early` | `weak-supply`: Enter did not confirm the payment | For its first 8 seconds the ordinary notice about the same payment covered the one that asks for Enter | The one that asks for the key is shown at once (`test_sale.c`, `unheard_shows_at_once_what_to_press`) |
| `4-clock-had-the-time-from-the-internet` | `clock`: the clock was not moved | The device was right: QEMU passes the internet on, so NTP had given it the true time, and with that a certificate from the future must be refused | The scenario runs without a network (`unshare -rn`) and says so if there is one |
