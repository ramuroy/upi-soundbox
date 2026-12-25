# Firmware review: robustness

25 December 2026. Independent review; the reviewer did not write the code. Security is covered by another review.

- **Reviewed:** `firmware/main`, `firmware/platform`, `firmware/components` at commit `40b2633`, against
  `docs/protocol.md`, `docs/architecture.md` section 6, decisions UP-020 to UP-024 and UP-034, the board's design
  record (sections 3 and 8), the ESP-IDF v6.1.1 sources and the WebSocket client component (1.9.0).
- **Method:** reading and tracing, plus a small host program that links the real `sb_link`, `sb_sale`, `sb_update` and
  `sb_setup` code to a model of the speaker's queue. No ESP-IDF build, no emulator run, no board.
- **Evidence:** *shown* = the host program did it. *traced* = follows from the code and the ESP-IDF sources.
  *suspected* = needs a board or a longer test.

## Verdict

**Not ready for a shop yet.** The protocol, money and state logic is careful, and most of it held. The most important
property, "a confirmed payment is announced, and no unconfirmed payment is ever announced as paid", is broken in two
places. Both can be fixed in the firmware alone:

1. A payment counts as handled when its sound is *queued*, not when it has been *heard*.
2. The Repeat key plays the full "payment received" sound while an unpaid sale is on the screen.

2 blockers, 4 major, 8 minor, 4 notes.

## Findings

| # | Grade | Finding | Where | Evidence |
|---|---|---|---|---|
| 1 | Blocker | A payment is stored and acknowledged about 3 seconds before it has been heard; a power cut or restart in between loses it for good | `components/link/src/sb_link.c:736-745`, `main/app.c:342-350` | shown |
| 2 | Blocker | Repeat makes an unpaid sale sound paid | `components/sale/src/sb_sale.c:581-588` | shown |
| 3 | Major | Presses of Repeat delay a real payment's sound, or drop it | `platform/sb_speaker/sb_speaker.c:304,318`, `main/app.c:348-350` | shown |
| 4 | Major | The step-down after low voltage can never happen on this board | `main/app.c:786`, `main/main.c:31`, `platform/sb_health/sb_health.c:49` | traced |
| 5 | Major | The first digit typed on the "Paid" screen is lost: 125 becomes 25 | `components/sale/src/sb_sale.c:603-607` | shown |
| 6 | Major | After the backend's database is restored or rebuilt, new payments are acknowledged and never announced | `components/link/src/sb_link.c:727-735` | shown |
| 7 | Minor | A cancelled update starts again by itself an hour later, in shop hours | `components/update/src/sb_update.c:139-147` | shown |
| 8 | Minor | A power cut or a 5-minute outage during the trial refuses a good version for ever | `components/update/src/sb_update.c:57-58,80` | shown |
| 9 | Minor | An error screen or a forgotten digit switches off the one-hour restart, dimming and night updates | `main/app.c:642-648,711` | shown |
| 10 | Minor | Payments older than 10 minutes are on the screen for 8 seconds only, the last one hides the others, and Repeat does not bring them back | `components/sale/src/sb_sale.c:172-176,482-485` | shown |
| 11 | Minor | The first Wi-Fi set-up can stop trying a good, stored network | `components/setup/src/sb_setup.c:26-29,99-107`, `main/app.c:467-470` | shown |
| 12 | Minor | Wi-Fi name and password are two separate flash writes | `platform/sb_store/sb_store.c:63-85,176-179` | traced |
| 13 | Minor | The backlight limit can be overwritten, also during an eFuse write (F4) | `platform/sb_screen/sb_screen.c:31-57`, `main/app.c:275-280` | traced |
| 14 | Minor | If `esp_wifi_connect()` returns an error, nothing tries again | `platform/sb_net/sb_net_wifi.c:82-85` | suspected |
| 15 | Note | The version being tried is stored after the start slot was switched | `platform/sb_ota/sb_ota.c:125`, `main/app.c:633-634` | shown (logic) |
| 16 | Note | A flash erase can stutter an announcement | `platform/sb_speaker/sb_speaker.c:36-37,207-209` | suspected |
| 17 | Note | Closing the set-up page can outlast the task watchdog | `platform/sb_net/sb_portal.c:215-220` | suspected |
| 18 | Note | A renewed certificate and a blocked NTP server can keep a device offline | `main/wall_clock.c:54-63` | suspected |

## Blockers

### 1. A payment is stored and acknowledged before it has been heard

`on_reliable()` calls `deliver`, stores the number, then acknowledges. The documents call this "announce, then store,
then acknowledge" and speak of a window of a few milliseconds. But `io_announce()` only puts the announcement in the
speaker's queue. The sound itself takes about 3.2 seconds for a short amount in one language (emulator logs), more in two
languages, 100 ms more on a weak source, and longer again if other sounds are waiting.

**Sequence.** `sale.paid` arrives. Within milliseconds the number is in flash and the acknowledgement is on its way. The
speaker starts its tone. Any of these now ends the sound:

- the plug is pulled, or the supply dips (the sound is itself a large load, so on a weak charger it can be the
  cause; to be measured on a board);
- a watchdog or a crash;
- the firmware's own restarts: `app.c:276-286` (update confirmed with a higher anti-rollback number: a payment re-sent
  just before `ready` is always cut off by `sb_speaker_quiet()`), `app.c:633-637` (update installed), `app.c:707`.

**Effect in the shop.** After the restart the server has nothing to send and the device shows an empty amount screen. The
customer has paid, the shopkeeper heard at most a tone. This is the fault that UP-034 says the order avoids.

**Shown.** In the host program the number was stored and acknowledged 0 ms after delivery; the sound ended at 3200 ms.
The emulator's power-cut test cannot see this: its `play()` (`sb_speaker.c:247`) takes no time, and the test accepts
"announced once, then cut within 60 ms" as a pass (`qemu/run.py:472-500`).

**Fix.**

1. Let the speaker report the end of each payment announcement to the `app` task. Only then store the number and
   acknowledge it. Keep the number in memory meanwhile, so that a re-sent message is not announced twice.
2. Before every planned restart, wait until the speaker is idle, with a limit of about 15 seconds.
3. Do this together with finding 4. Otherwise a weak charger gives an endless loop: announce, dip, restart, announce.
4. Make the emulator's `play()` take real time and cut the power at 0 to 5 seconds. Correct the "few milliseconds" in
   protocol section 6, UP-034 and the firmware README.

### 2. Repeat makes an unpaid sale sound paid

`sb_sale_on_key()` handles Repeat before it looks at the state, so it works in REQUESTING, SHOWING and CHECKING. The
speaker plays the same tone and the same words as for a new payment; `repeat` is only written to the log.

**Sequence.** Customer A pays ₹150. Customer B also owes ₹150, and the QR is on the screen. B stands in front of the device
to scan it and presses Repeat. The device says "Payment received, one hundred and fifty rupees".

**Effect in the shop.** B leaves without paying. The shopkeeper was told to trust the voice (goal G1). With a different
amount it still works on anyone who listens for the tone only.

**Shown.** With the second sale in SHOWING, Repeat produced a payment announcement with exactly the same clips.

**Fix.** Ignore Repeat while a sale is open (REQUESTING, SHOWING, CHECKING). In the other states start it with a different
tone and a spoken "Repeat" or "Last payment", which needs one new clip per language.

## Major

### 3. Repeat presses delay or drop a real payment's sound

Each press queues a full announcement. The queue has 12 places and plays them in order.

**Sequence.** Someone presses Repeat several times, then the next customer pays.

**Effect in the shop.** Five presses: the new payment is heard 15.5 seconds late. Thirteen presses: the queue is full,
`sb_speaker_announce()` returns false, `io_announce()` writes a log line, and the payment is stored and acknowledged all
the same. It is never heard; only the "Paid" screen shows it, for 5 seconds. If the speaker did not start at all
(`app.c:789`), every payment goes this way and the screen does not say so.

**Shown**, both numbers.

**Fix.** At most one repeat waiting, and drop waiting repeats and key tones when a payment arrives. Treat "not queued" as
"not handled": do not store or acknowledge, try again. Show "No sound" on the screen when the speaker did not start.

### 4. The step-down after low voltage can never happen

Rule F2 asks for lower limits after a low-voltage restart. The firmware does this when the reset reason is `BROWNOUT`.

**Why it never is.** The chip's own detector is at its default level, about 2.44 V. The board's supervisor U4 trips at
2.87 to 2.99 V and holds CHIP_PU low, with no capacitor to delay it. It always acts first, and even if the detector had
fired, U4 would still take the whole chip down afterwards. ESP-IDF then reports power-on (`reset_reason.c`, code 0x01).

**Effect in the shop.** If a weak charger dips at a loud sound, it does so again at the next one, because the limits stay
the same. The brownout counter stays at zero, and the `status` message tells the operator `poweron`. Together with
finding 1, each payment cut off this way is lost.

**Fix.** Do not depend on the reset reason. Write a mark to flash before a sound starts on a source that is not known to be
strong, and clear it when the sound has ended. A mark found at start-up means "restarted during a sound": count it and use
the lower limits. This costs two small writes per payment on weak sources only. Or keep a "running" mark and treat several
short runs in a row the same way.

### 5. The first digit on the "Paid" screen is lost

In PAID, CLOSED and ERROR any key goes back to the amount screen, and that key is thrown away. PAID lasts 5 seconds, which
is when the shopkeeper of a busy counter types the next amount.

**Sequence.** A payment is confirmed. The shopkeeper types 1 2 5 Enter at once.

**Effect in the shop.** The sale is opened for ₹25. The screen shows it and the voice says it, but the shopkeeper must notice.
If not, ₹100 is lost.

**Shown:** the request went out for 2500 paise.

**Fix.** When the key is a digit or the dot, go to IDLE and pass the same key on to the amount entry. Change the sentence
"5 s or any key" in architecture section 6.3 to match.

### 6. After a database restore, payments are acknowledged and never announced

The device ignores every message whose number is not above its stored one, and acknowledges it.

**Sequence.** The backend's database is lost or restored from an older copy, or the device is added again with
`device add --id --key-file`. The server's numbers start again lower. A factory reset does not help: it keeps the number.

**Effect in the shop.** Payments are confirmed, the device acknowledges them, says nothing and shows nothing. This goes on
until the server passes the old number, which can be hundreds of payments. Neither side reports an error.

**Shown.** Device at 500, server sending 497 to 501: five acknowledgements, one announcement.

**Fix.** Put the server's highest used number in `ready` (or the device's stored number in `hello`). If the server is
behind, the server jumps ahead of the device's number before it sends anything. Until then, let the device show
"Payment numbers do not match" instead of staying silent, and let the backend's restore steps raise `next_msg`.

## Minor

**7. A cancelled update comes back.** `sb_update_on_failed()` clears the shopkeeper's confirmation only after the third
try. After Cancel the device downloads again 60 minutes later, the moment the amount screen is empty. The "Installing"
screen then covers the sale screen and blocks the keys for minutes. *Fix:* on "cancelled", clear `confirmed` and wait for
a new confirmation or the quiet hour.

**8. A good version is refused for ever.** If the power is cut or the internet is out for 5 minutes before the first
`ready` of a new version, the bootloader goes back and `sb_update_init()` marks the version as refused. A device without a
battery is unplugged often, and an outage at 03:30 can hit many devices at once. They stay on the old firmware until a new
version number is published. *Fix:* refuse only after two or three failed trials, and do not count a trial in which the
network itself never came up.

**9. "Idle" is too strict.** `shop_is_idle()` needs an empty amount screen. After one Enter without a server the ERROR
screen stays until a key is pressed; a QR that was open when the link fell stays in CHECKING. In both cases the one-hour
restart, the last resort against a stuck network, never runs. The host program showed both states unchanged after three
hours. *Fix:* let ERROR return to IDLE after 30 seconds, clear a forgotten entry after some minutes, and let the restart
depend on "no key for 10 minutes" instead.

**10. Old payments are easy to miss.** Over 600 seconds old, a payment gets a tone and a notice for 8 seconds (5 seconds if
its sale is still on the screen). Two such payments arrive milliseconds apart, so only the second is ever seen. Repeat then
plays the tone again without an amount and shows nothing. The "Installing" screen hides notices completely
(`app.c:380`). *Fix:* keep notices for old payments until a key is pressed, one after the other, and let Repeat show the
amount on the screen.

**11. First set-up can strand the device.** After the network was joined and stored (CHECKING), two failed joins, for
example because the router restarts, lead to FAILED and `sb_net_leave()`. Without `from_menu` there is no time limit, so
the device stays on the set-up screen although a good network is stored. A power cycle helps. *Fix:* once a network is
stored, keep trying it, whatever the set-up screen shows.

**12. Name and password are two writes.** The comment in `set_strs()` says "one commit", but `nvs_commit()` does nothing in
this ESP-IDF; every `nvs_set_str()` is written at once. A power cut in the millisecond between them leaves a new name with
the old password, or with none. *Fix:* store both in one blob.

**13. Backlight limit.** `apply()` runs in the `app`, `source` and `screen` tasks without a lock. A task that read the old
limit can write 100 % after another task has set 25 %, and it stays until the next change. During `confirm_update()` a new
reading in the `source` task calls `sb_screen_cap()` and switches the light on again while the eFuse is written. *Fix:* a
mutex around `apply()`, and an "off until restart" flag like the speaker's `quiet`.

**14. A failed connect is not repeated.** `retry()` ignores the result of `esp_wifi_connect()`. An error means no
connection attempt and therefore no event, and only an event starts the next try. ESP-IDF's header names
`ESP_ERR_WIFI_STATE` around scans; opening Wi-Fi set-up from the menu starts a scan, and Cancel within a second or two
rejoins while it runs. The device would then show "No Wi-Fi" until the one-hour restart. *Fix:* start the timer again on
any result other than `ESP_OK`.

## Notes

**15. Order of the update's writes.** `esp_ota_set_boot_partition()` runs before `trying` is stored. A power cut in between
starts the new version without a record. If that version is bad, it is rolled back, not refused, and installed again.
*Fix:* store `trying` first; `sb_update_init()` must then tell "never started" from "rolled back".

**16. Sound during flash erase.** The I2S buffers hold 40 ms and the driver's interrupt is not IRAM-safe. While a flash
sector is erased (tens of milliseconds, more when worn) both cores wait, and old buffers can be played again. This can touch
announcements during an update. *Fix:* 100 ms or more of buffers; listen for it on the first board.

**17. Closing the set-up page.** `httpd_stop()` waits for the server task while `app` is not feeding its 8-second watchdog.
A phone that leaves while the page is being sent can hold the server for 5 seconds, or 10 if part of a piece was accepted.
*Fix:* send and receive time-outs of 2 seconds.

**18. Clock.** If NTP is blocked, the device starts from the last day it was connected. A certificate renewed since then is
"not yet valid", so it can never connect and never learns the time. *Fix:* ask a second time source, and say "Clock not
set" on the screen.

## Checked and found right

- **Amounts:** unsigned 64-bit paise with a hard maximum, no overflow in entry, parsing, formatting or speech. A
  sentence with a missing clip falls back to the tone, so a wrong amount is never spoken.
- **PAID has one way in:** `sale.paid` in an authenticated frame. Time-outs, `ready` and lost links never lead there. An
  amount that differs from the request is not announced.
- **Late payments:** after Cancel, expiry or a restart a payment is announced as late. A request the device gave up on is
  cancelled at the server when it turns up.
- **Duplicates:** a re-sent message is not announced again; a failed store holds back the acknowledgement. The server
  sends messages in number order, and it cuts payer names to the length the device accepts.
- **WebSocket worker:** the hand-over buffer, the semaphore and the connection numbers. A late event of an old connection
  is ignored; no deadlock between worker, client task and `app` was found; a dead socket is noticed in about 30 seconds.
- **Wi-Fi:** a changed address without a disconnect is recovered through the ping. Retry delays are bounded.
- **Update download:** size, SHA-256, signature (release build), version and slot are checked before the switch. A cut during the download
  or before the switch leaves the old version running. An eFuse write missed by a power cut is made up by the bootloader.
- **Flash storage:** single values survive a power cut at any point. Wear is no concern: one small entry per payment.
- **Watchdogs:** interrupt, task and RTC watchdog are on; long steps at start-up feed them.
- **Drivers against ESP-IDF v6.1.1:** I2S format (16 kHz, 512 kHz bit clock), SPI half-duplex with chip-select timing and
  the one-clock dummy of the ID read, LEDC at 25 kHz, ADC calibration, the eFuse HMAC call.
- **Board:** every pin in `sb_board.h` matches section 3. Rules F1, F3, F6 to F10, F12, F13 and F14 are
  followed in the code; F5 is work for the bench. F2 is not (finding 4), F4 has a gap (finding 13), F11 has two (findings 12 and 15).
- **Keypad:** late or bunched scans cannot shorten the debounce time.

## Not checked

- Anything that needs the board: real sound, supply dips, panel, keypad contacts, CC readings, Wi-Fi driver timing,
  eFuse writes, Secure Boot and flash encryption.
- Memory and stack with the real Wi-Fi driver. The Wi-Fi event handler has never run: the emulator uses Ethernet. The
  system event task has a stack of 2304 bytes.
- Free memory with two TLS connections open during an update on real hardware.
- No emulator run and no full build was made for this review. The host program was not added to the repository.
