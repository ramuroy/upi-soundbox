# Resolution of the robustness review

*25 December 2026. Belongs to [`README.md`](README.md), the review at commit `40b2633`.*

All 18 findings were checked in the code first. **All are true; none was disputed.** All 18 are changed in
the code. How well each is proved differs, and the table says so:

- **test**: a host test covers it (`firmware/host_tests/`).
- **fault**: putting the old behaviour back on purpose makes a test fail (`host_tests/py/fault_injection.py`).
- **emulator**: seen in a run of the real firmware against the real backend (`firmware/qemu/run.py`).
- **no test**: the code was changed and compiles, and nothing has exercised that path yet.

| # | Status | What was done | Proof |
|---|---|---|---|
| 1 | Done | A payment counts as handled when the speaker reports that its last sample has gone out. Then its number is stored, then acknowledged. Until then it waits in memory (64 messages at most). A message sent again meanwhile is neither announced again nor acknowledged. A sound that fails is tried 3 times, then the payment stays on the screen with "No sound" until a key confirms it. Planned restarts wait for the sound, at most 15 s. New component `announce` | test: `test_announce.c` (`handled_only_when_the_sound_has_ended`, `cut_short_is_tried_three_times_then_shown`, `a_dead_speaker_never_blocks_the_shop`), `test_link.c` (`waiting_*`), `test_sale.c` (`handled_is_not_said_before_the_sound_ends`, `unheard_*`), `test_fuzz.c` with random power cuts. fault. emulator: `sale` |
| 2 | Done | Repeat works in IDLE, PAID and CLOSED only, for two minutes. Notice tone, words "Last payment", and the screen shows amount and age. Without the clip: the tone alone | test: `test_sale.c` (`repeat_key`), `test_announce.c` (`a_repeat_and_a_test_have_another_tone`, `a_missing_mark_leaves_the_tone_alone`), `test_ui.c`. fault. emulator: `sale` |
| 3 | Done | At most one repeat and one tone wait. A payment throws both away and is next | test: `test_announce.c` (`one_repeat_waits_and_a_payment_goes_first`). fault |
| 4 | Done | A note in flash before each sound, taken back after it. Found at start-up, it lowers the load in steps: careful limits, then lowest volume with the backlight off, then no sound and a screen that waits for a key. So announce, dip, restart, announce ends after three times | test: `test_announce.c` (`the_endless_loop_ends`, `a_strong_source_ends_the_trouble`, `note_*`). fault. emulator: `weak-supply`. **A board must show whether the steps are low enough** |
| 5 | Done | A digit or the dot on PAID, CLOSED and ERROR is the first key of the next amount. The test found one more fault of this kind: after ERROR the digit was added to the old amount | test: `test_sale.c` (rows of PAID, CLOSED, ERROR) |
| 6 | Done | The server's numbers follow the clock in milliseconds, so they only grow. The device reports its number as `hello.last`, and refuses a number of 0 or above 2^53 − 1 without storing it. The server's half is in `backend/` | test: `test_link.c` (`hello_tells_the_last_number_handled`, `reliable_number_out_of_range_is_not_stored`) |
| 7 | Done | Cancel is no failure: the update starts again only after a new yes or in the night | test: `test_update.c` (`cancelled_download`) |
| 8 | Done | A version is refused after 3 trials that had a network, or 6 in all, not after the first | test: `test_update.c` (`rolled_back`, `trials_without_a_network_count_half`) |
| 9 | Done | ERROR goes by itself after 30 s, a forgotten amount after 5 minutes. The one-hour restart depends on 10 minutes without a key, not on the state | test for ERROR and the amount: `test_sale.c`. **The restart rule in `main/app.c`: no test** |
| 10 | Done | Payments older than 10 minutes, and alerts, stay on the screen until Enter, one after the other, with the number that wait | test: `test_sale.c` (`old_payments_and_alerts_stay_until_a_key`, `notices_never_overflow`) |
| 11 | Done | A stored network is never given up | test: `test_setup.c` (`a_stored_network_is_never_given_up`) |
| 12 | Done | Wi-Fi name and password are one value in flash, so one write | **no test** of a cut between; the emulator's `setup` reads and writes it |
| 13 | Done | The backlight has one owner that takes the lower of the wish and the limit | **no test** |
| 14 | Done | Any error of `esp_wifi_connect()` leads to another try | **no test**: the emulator has no Wi-Fi |
| 15 | Done | First the record, then the switch of the start slot. A record without a switch is recognised as "never started" | test: `test_update.c` (`never_started`) |
| 16 | Done | Larger I2S buffers, and the I2S interrupt runs from RAM | **no test**: only a board can show it |
| 17 | Done | Sends and receives of the set-up page wait 2 s at most and stop when the page closes | **no test** of the slow case |
| 18 | Done | If "not valid yet" is the only fault in the server's whole chain, the clock moves to that certificate's first day. The connection is still refused; the next one is checked in full. An NTP answer from before the build day or the last known time is not used. The screen says "Clock not set" | test: `test_clock.c` (the rules). emulator: `clock`, with a certificate that begins about 300 days after the build day, once from the right authority and once from an unknown one |

Some of the new tests do not compile on the old code, because the interfaces changed. So "it failed before"
is shown by the faults, which put the old behaviour back: 101 of 102 were caught, and the last one cannot
happen. All results: `firmware/qemu/results/2026-12-25-after-review/`.

## Found on the way

- `build.sh` kept the configuration of an old build folder when `sdkconfig.defaults` changed. The new
  certificate option was therefore missing in builds that looked right, and the device could not connect.
  The first emulator run showed it. `build.sh` now makes a new configuration, and `sb_trust.c` does not
  compile without the option.
- After a restart the server sends waiting payments before `ready`, and only `ready` says that the gateway
  is a test one. Such a payment was announced as a real one. Now nothing is announced before the first
  `ready` after a start (`test_announce.c`, `nothing_is_said_before_the_settings_are_known`).
- When a payment outside a sale could not be played, the ordinary notice of 8 seconds covered the notice that
  asks for Enter, and an Enter in that time was lost. The one that asks is now shown at once (`test_sale.c`,
  `unheard_shows_at_once_what_to_press`).

The failed emulator runs that showed these are kept in `firmware/qemu/results/2026-12-25-after-review/failed/`.

## Left to do

1. **Emulator scenario for "Not confirmed"**: the mock gateway must be able to give no answer when the server
   asks it about a sale at its end. Expected: "Checking payment", then "Not confirmed" until a key is pressed.
   The unit tests cover the device's side (`not_confirmed_stays_until_a_key`).
2. **Tests for 9 (restart rule), 12, 13, 14 and 17.** They sit in `platform/` and `main/`, which have no host
   tests. A small set of fakes for NVS, LEDC and the Wi-Fi calls would do.
3. **The other fuzz harness**, `host_tests/fuzz/`, is not part of this change. It must follow the new
   interfaces: `sb_link_handled`, `sb_sale_io_t.handled`, `sb_update_init` with the state structure, CLOSED
   that does not end by itself for "Not confirmed", and `stored` in the set-up.
4. **Voice clips to record**: 520, 521, 1291, 1292 (`components/voice/data/clips.tsv`).

## Decided, not begun

Three things were decided on the same day and nobody has started them. The design is settled; build them in
this order.

**1. The QR and what stands under it** (NPCI's QR guideline of June 2026, `docs/research/india-compliance.md`
sections 2 and 6).
- The QR takes at least 60 % of the height of the design. Payloads that fit version 8 are always drawn at
  version 8 with 4-pixel modules, never smaller: pass 8 as the minimum version to the encoder. Level M where it
  fits, otherwise L, as today.
- Under the QR: "shop name | UPI ID". The UPI ID is the `pa` value of the QR string, percent-decoded, cut
  with an ellipsis if it is too long, and used for nothing else. If `pa` is missing or odd: the shop name
  only. The amount stays the largest text.
- To change with it: `components/qrlayout` with its tests and header text, `components/ui`, and section 6.4
  of `docs/architecture.md`.

**2. A test authority for the bench** (`hardware/main-board/bring-up/functional-test.md`, section 13).
- Only in the `dev` configuration: one extra certificate authority from a file in `local/`, chosen at build
  time. A release build must refuse to compile with it, in the way `platform/sb_devkey/sb_devkey.c` refuses the
  development key, and the test of that guard must cover it. A `dev` build that has it says so on the screen at
  start.

**3. A small bench menu or console**, in `dev` builds only.
- Steady tone at the highest allowed level, a fixed backlight level, key numbers and colour bars, both CC
  readings each second, the reference of a new sale in the log. A Wi-Fi burst only if it costs little.
- It must not be able to produce a payment announcement or the success tone.
- Then give the exact commands to section 13 of the bring-up guide, which now goes around these gaps by hand.
