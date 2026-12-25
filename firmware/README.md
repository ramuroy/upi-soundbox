# upi-soundbox firmware

The device side of the project: ESP32-S3, C, ESP-IDF v6.1.1 (decision UP-024). The design is in
`../docs/architecture.md` section 6, the wire format in `../docs/protocol.md`.

## Status

Read this first.

- **Here now:** the device logic with its tests on a PC, and the ESP-IDF application around it:
  display, sound, keypad, USB source, Wi-Fi with set-up page, TLS link, storage, updates.
- **It has run in an emulator, not on a board.** The real firmware ran in QEMU against the real
  backend with its mock gateway (`qemu/results/`). QEMU has no Wi-Fi, SPI, I2S, ADC or keypad:
  those drivers compile and follow the datasheets, and nothing has proved them yet. The list is
  under "What only a board can prove".
- **The board is not built.** Pins and limits are paper values from
  `../hardware/main-board/design/architecture.md`, all in one file:
  `platform/sb_board/include/sb_board.h`.
- **No release device exists.** The release configuration builds up to the signing step. It has
  never been signed, flashed or started.
- **There is no final voice.** The tool can make a placeholder pack with a machine voice for
  development. Nobody has yet listened to and approved a voice.

## Layout

| Folder | What is in it |
| --- | --- |
| `components/` | Logic without hardware or ESP-IDF; every one has host tests |
| `platform/` | One ESP-IDF component per piece of hardware or system service |
| `main/` | Start-up, the application task, the clock |
| `certs/` | The certificate authorities the device trusts |
| `host_tests/` | Tests on a PC |
| `qemu/` | The runner for the emulator, and the results of its runs |
| `tools/` | Voice packs, fonts, provisioning images, source checks |
| `local/` | Never committed: test certificates, working files |

## Build

Needs ESP-IDF v6.1.1 in the environment. The only managed component is `esp_websocket_client`
1.9.0, pinned in `main/idf_component.yml` and `dependencies.lock`.

```sh
./build.sh dev                          # a board on the bench
./build.sh dev -p /dev/ttyACM0 flash monitor
./build.sh qemu                         # the emulator; first: python3 qemu/run.py certs
./build.sh release                      # unsigned; see "Release builds"
```

| | dev | qemu | release |
| --- | --- | --- | --- |
| Device key | eFuse, or NVS with a notice on every screen | the same | eFuse only; the option for NVS cannot be switched on, and forcing it is a build error |
| Trusted authorities | `certs/roots.pem` | one local test authority instead | `certs/roots.pem` |
| Secure Boot, flash and NVS encryption, anti-rollback | off | off | on |
| Network | Wi-Fi | emulated Ethernet | Wi-Fi |

No build has a way to connect without TLS or to skip the certificate check.

ESP-IDF reads the `sdkconfig.*` files only when it makes a build folder. `build.sh` therefore makes
a new configuration when one of them is newer than the folder's.

## Components

| Component | Header | What it does |
| --- | --- | --- |
| `common` | `sb_types.h`, `sb_key.h` | Shared types: amounts in paise, time in ms, logical keys |
| `amount` | `sb_amount.h` | Amount entry and limits, Indian digit grouping |
| `keypad` | `sb_keypad.h` | 4x4 matrix scan: debounce, ghost keys, stuck keys, auto-repeat |
| `link` | `sb_link.h`, `sb_json.h` | Handshake, authenticated frames, reliable messages, back-off; strict JSON |
| `sale` | `sb_sale.h` | The sale state machine and what the screen and speaker are told |
| `announce` | `sb_announce.h` | Which sound comes next, whether it was heard to its end, the note about restarts during a sound, tone and clips of each announcement |
| `voice` | `sb_voice.h`, `sb_voicepack.h` | Amount to clip list in English and Hindi; voice-pack reader |
| `qrlayout` | `sb_qr.h` | QR encoding, module size, position, strip-by-strip drawing |
| `qrcodegen` | `qrcodegen.h` | Project Nayuki's QR encoder, vendored unmodified (MIT) |
| `power` | `sb_power.h` | USB-C current class from the CC pins, and the limits that follow |
| `ui` | `sb_ui.h`, `sb_font.h` | Every screen as a list of lines, bands and a QR, drawn strip by strip; Spleen font (BSD 2-clause) with an own rupee sign |
| `menu` | `sb_menu.h` | The Menu key's pages |
| `setup` | `sb_setup.h` | Wi-Fi set-up: steps, access point name and password, the web page and its form |
| `sound` | `sb_sound.h` | Tones, clips and gaps as samples, with volume and limits |
| `update` | `sb_update.h` | When an update is installed, tried, confirmed or given up |
| `wsmsg` | `sb_wsmsg.h` | WebSocket fragments put back together |
| `chord` | `sb_chord.h` | Two keys held from power-up: factory reset |
| `clock` | `sb_clock.h` | Which time to believe: NTP, a certificate that is not valid yet |
| `lockdown` | `sb_lockdown.h` | Which protection a release device lacks |

Rules every component keeps: no memory allocation, no ESP-IDF or FreeRTOS headers, public names
start with `sb_`. `tools/lint_sources.py` checks them.

## Run the tests

Needs `make`, `gcc` and `python3`; `uv` for the Python tests.

```sh
cd host_tests
make test
```

This runs every C test twice: once with the address and undefined-behaviour sanitizers, once
optimised without them. Then it runs the Python tests, which decode the drawn QR with an
independent reader and check the voice-pack tool against the C reader.

The sanitizer build needs gcc's runtime libraries (Fedora: `sudo dnf install libasan libubsan`).
Without them use `make test-plain py`. `make fuzz` runs the fuzz tests for longer.

`python3 py/fault_injection.py` breaks the code on purpose in a temporary copy, one fault at a
time, and checks that a test fails. Last result, in
`qemu/results/2026-12-25-after-review/fault-injection.txt`: 101 of 102 caught, and the last one
cannot happen (the file says why).

## Tasks

`sb_link`, `sb_sale`, `sb_announce`, `sb_menu`, `sb_setup` and `sb_update` have no locks. Only the
`app` task calls them. `sb_keypad` belongs to the `keypad` task alone, `sb_power` to `source`,
`sb_sound` to `speaker`. Everything else reaches the `app` task through one queue.

```text
 keypad ──────── key ────────────┐
 source ──────── power class ────┤
 speaker ─────── heard, or not ──┤
 Wi-Fi, set-up page ── network ──┤   events (32)    ┌───────────────────────────┐
 ota ─────────── progress ───────┼─────────────────►│ app: link, sale, menu,    │
 WebSocket client ── message ────┘                  │      set-up, update rules │
        ▲      (waits until taken)                  └──┬──────────┬─────────┬───┘
        │                                 newest screen│ announce │ command │
        │                                          (1) ▼      (1) ▼     (6) ▼
        │                                           screen     speaker   ws worker
        └──────────── opens, sends, closes ─────────────────────────────────┘

 source ── limits, directly ──► screen backlight, speaker volume, Wi-Fi power
```

| Task | Priority | Stack | Owns |
| --- | --- | --- | --- |
| `keypad` | 12 | 3 KB | the matrix, `sb_keypad`; wakes every 1 ms |
| `source` | 11 | 3 KB | the ADC, `sb_power`; every 5 ms |
| `speaker` | 10 | 4 KB | I2S, the amplifier's SD_MODE pin, `sb_sound`, the voice pack |
| `app` | 7 | 8 KB | all rules; acts at least every 50 ms |
| `ws` | 6 | 4 KB | opening, sending and closing, which can block |
| `screen` | 4 | 4 KB | SPI, the panel |
| `ota` | 3 | 8 KB | only while an update is downloaded |
| `ws_client` | 5 | 7 KB | the managed component's task: TLS and receiving |
| `httpd` | 5 | 6 KB | only while set-up is open: the page |

**Watchdogs (UP-009).** The interrupt watchdog and the task watchdog are on; every task above
except `ota` and `ws` reports to the task watchdog, and `app` restarts the device when `ws` hangs
for 90 seconds. The bootloader's RTC watchdog stays on for as long as the device runs: ESP-IDF
switches it off before the application starts unless told not to, so `sdkconfig.defaults` sets
`CONFIG_BOOTLOADER_WDT_DISABLE_IN_USER_CODE` and `app` feeds it. Turning any of them off in the
configuration is a build error (`sb_health.c`).

**A payment.** `sb_link` hands a payment over and keeps its number in memory. `sb_announce` gives
the sounds to the speaker one at a time. When the speaker reports that every sample of a payment
has gone out, the number is stored in flash, and then acknowledged. A power cut before that makes
the device announce it again after the restart. A payment that the speaker cannot play stays on the
screen until a key confirms it. The emulator run cuts the power at random moments in the 5 seconds
after an announcement begins.

**Planned restarts** (an update, a roll-back, a factory reset) wait for the end of the sound, at
most 15 seconds.

## The board's firmware rules

Section 8 of the board's design record, and where each rule is kept.

| Rule | Where |
| --- | --- |
| F1 start limited, wait 30 ms, one decision at 328 mV with 15 mV dead band | `sb_source`, `sb_power_cc_from_sense` |
| F2 weak source: backlight 25 %, sound -8 dB | `sb_board.h`, `sb_source`. "No audio during Wi-Fi bursts" is only approached: each sound starts 100 ms late, when the frame that brought the payment has been answered on the air and the note and the new picture are written, and Wi-Fi sends at 13 dBm. The radio answers the access point by itself; software cannot stop that. The acknowledgement goes out after the sound |
| F2 after a restart during a sound | `sb_announce`. The chip cannot tell a dip of the supply from switching on, so a note in flash (`power`/`sound`) is written before each sound and taken back after it. A note found at start-up: 1st time backlight 15 % and sound 25 %, 2nd time the lowest volume and the backlight off during the sound, 3rd time no sound; the payment is on the screen until a key confirms it. A sound that is heard on a strong source clears it, and so does switching on without a note |
| F3 no pull and no drive on GPIO1, GPIO2 | `sb_source` only gives them to the ADC |
| F4 eFuse writes with radio, sound and light off | `confirm_update` in `app.c`: the anti-rollback counter is the only eFuse the application can write |
| F5 | burnt on the bench, see "Release builds" |
| F6, F7 amplifier order, at most 1.5 W | `sb_speaker`, `SB_AUDIO_CEILING_PCT` |
| F8 keypad | `sb_keys`, `sb_keypad` |
| F9 panel reset, ID, report | `sb_panel`: an alert tone at start-up. The picture is sent all the same, so a broken read line does not cost the display |
| F10 | `sb_screen`: 25 kHz, 30 % after a minute without a key |
| F11 | NVS only, committed before anything depends on it |
| F12 | power management is not compiled in |
| F13 factory reset | Clear and Enter held from power-on for 8 seconds. Erases the Wi-Fi and the menu settings; keeps the identity, the last message number, the note about the sound and the update state |
| F14 | above |

## Flash

| Partition | At | Size | Used |
| --- | --- | --- | --- |
| bootloader | 0x0 | 64 KB up to the table | 21 KB, release 36 KB before its signature |
| `nvs` | 0x11000 | 64 KB | settings and identity |
| `ota_0`, `ota_1` | 0x30000, 0x330000 | 3 MB each | release 1,114,112 bytes before its signature (35 %), dev 1,109,440 |
| `audio_a`, `audio_b` | 0x630000, 0xA30000 | 4 MB each | placeholder pack 3.82 MB |

Static RAM of the release build: 144,902 of 341,760 bytes (42 %): 76,559 of data and 68,343 of
code that must run from RAM. The other 197 KB are heap, which also holds the task stacks.
In the emulator, without the Wi-Fi driver, at least 198 KB of heap stayed free and every task of
this project kept 1.5 KB of stack or more. Development builds log these figures every minute.

## Set up a development board

```sh
soundboxctl device add --merchant 1 --key-out dev.key          # in the backend
python3 tools/provision.py dev --id ID --host HOST --key-file dev.key --out local/nvs.bin
python3 tools/voicepack.py placeholder dev.sbvp
./build.sh dev -p PORT flash
esptool --chip esp32s3 -p PORT write-flash 0x11000 local/nvs.bin 0x630000 dev.sbvp
```

`local/nvs.bin` holds the device key in clear text, and the Wi-Fi password if one was given. The
tool refuses to write it anywhere else inside the repository. `local/` is not committed.

Without a stored network the device opens its set-up access point by itself; scan the two codes
on the screen.

## Release builds

**Not tried on a board yet. Burning eFuses cannot be undone: go through this on one board that
may be lost before any other.** The firmware and its tools never burn a key; every step is a
person's, over USB in download mode, when radio, sound and light are off (F4).

1. Two RSA-3072 signing keys, made and kept offline. They never touch this repository.
2. `./build.sh release`, then sign `bootloader.bin` and `upi-soundbox.bin` offline with
   `espsecure sign-data --version 2`.
3. `tools/provision.py release` makes the encrypted NVS image and the two key files of one device.
4. Burn, **before the first start**, because Secure Boot locks the read protection afterwards:

   | Block | What | Purpose |
   | --- | --- | --- |
   | KEY0 | digest of the first signing key | `SECURE_BOOT_DIGEST0` |
   | KEY5 | digest of the spare key. The first start revokes every digest slot that is still empty, and KEY5 cannot hold a flash-encryption key on this chip | `SECURE_BOOT_DIGEST1` |
   | KEY3 | `device-hmac.bin`, read-protected | `HMAC_UP` |
   | KEY4 | `nvs-hmac.bin`, read-protected | `HMAC_UP` |

   Also `VDD_SPI_FORCE` with `VDD_SPI_TIEH`, and `DIS_USB_OTG_DOWNLOAD_MODE` (F5). Never
   `STRAP_JTAG_SEL`.
5. **Read them back** before going on: `espefuse --chip esp32s3 -p PORT summary`. KEY3 and KEY4
   must have the purpose `HMAC_UP` and show question marks instead of the key, KEY0 and KEY5 must
   have their digest purposes. The first start locks the read protection as it is then: a key that
   is readable stays readable for good, and that board must not be sold.
6. Flash the signed images, the NVS image and the voice pack. The first start burns the flash
   encryption key into KEY1 and KEY2, encrypts the flash and switches Secure Boot on.
7. The firmware checks the result at every start: Secure Boot on, flash encryption in release mode,
   KEY3 and KEY4 read-protected. If one is missing, the screen names it and the device does not
   sell.
8. Delete the key files.

**The anti-rollback counter**, `CONFIG_BOOTLOADER_APP_SECURE_VERSION` in `sdkconfig.release`: raise
it by one in every release that closes a security hole, and in no other. Without that, whoever
controls the backend can offer the old signed image with the hole again. The eFuse field has 16
steps in all. Such an update restarts once more after its first connection, to write the counter
with the radio off.

## Emulator

```sh
python3 qemu/run.py certs               # once; then build again
./build.sh qemu && ./build.sh qemu-next && ./build.sh qemu-nvs
python3 qemu/run.py test --out qemu/results/DATE-NAME
```

The runner starts its own backend, database and ports and stops them again. It needs
`backend/.venv`. Scenarios: `sale` (acknowledged only after the sound, the Repeat key, restarts,
power cuts during and after an announcement), `weak-supply` (three restarts during the same sound,
then the screen and a key), `impostors` (unknown authority, wrong host name, wrong key), `clock` (a
server certificate that is not valid yet), `efuse` (device key in the emulated key block),
`release-store` (encrypted NVS from `provision.py release`), `setup` (page, form, factory reset),
`update` (damaged file, good file, roll-back; takes seven minutes).

`clock` must run without a network, or the device gets the true time by NTP:
`unshare -rn sh -c "ip link set lo up; python3 qemu/run.py test clock"`.

The mock gateway is a test gateway, so in these runs every payment is marked "TEST".

## What only a board can prove

- The panel: init values, colours, orientation, its ID, 40 MHz SPI, reading at 4 MHz.
- The sound: level, clicks, the amplifier's start and stop, the 1.5 W ceiling.
- The keypad pins, the 1 ms scan beside Wi-Fi, stuck and ghost keys with real contacts.
- The CC readings: ADC error against the 15 mV dead band, and the time from a source change to
  lower consumption (USB allows 60 ms).
- Wi-Fi: joining, set-up from real phones, beside a running station, at 13 dBm; the current drawn.
- Secure Boot, flash encryption and the release image as a whole; the anti-rollback counter.
- Brownout behaviour, and flash writes during a real power cut. Above all whether the steps after a
  restart during a sound are low enough for a weak charger.
- That a sound has no gap while the flash is erased (`CONFIG_I2S_ISR_IRAM_SAFE` and larger buffers).
- Memory and stack with the real Wi-Fi driver.

## Things to know

- **Only `upi://` strings are drawn.** `sb_link` closes the connection if the server sends
  anything else as a QR payload, so a faulty or hostile server cannot make the counter show a web
  link. Cashfree's sandbox QR holds an `https://` simulator link, so that sandbox cannot be shown
  on the device as it stands (`../docs/research/gateway-sandboxes.md`).
- **QR size.** Up to 152 bytes the modules are 4 pixels wide. From 153 to 425 bytes they are 3
  pixels, which is harder to scan. Longer strings are refused.
- **Time.** Certificates have dates and the board has no clock battery. The device starts from the
  build day or the last time the backend gave, and asks NTP for up to 5 seconds. An answer from
  before that start is not used. If the server's certificate is "not valid yet" and nothing else in
  its chain is wrong, the clock is moved to the certificate's first day; that connection is refused
  all the same, and the next one is checked in full. Until a time is known the screen says "Clock
  not set". `ready` brings the authenticated time, which wins.
- **Updates** install after a confirmation in the menu, or by themselves between 03:00 and 04:00
  Indian time after 10 idle minutes. Cancel stops the download until the next night. A new version
  that cannot connect within 5 minutes goes back. The same version is tried again and refused after
  3 trials that had a network, or 6 in all.
- **"TEST" on the screen** means that the server uses a test gateway. Nothing paid there is money.
- **The menu has no PIN.** Anyone at the keypad can open the Wi-Fi set-up. That is an open choice
  (security review, S-n2); nothing in the menu can announce a payment.

## Voice packs

`tools/voicepack.py` builds, checks and unpacks voice packs. The clip list is
`components/voice/data/clips.tsv`; `gen-c` makes the C table from it.

```sh
python3 tools/voicepack.py list
python3 tools/voicepack.py placeholder dev.sbvp   # machine voice, development only
python3 tools/voicepack.py verify dev.sbvp
```

Four clips were added for the Repeat key and for test gateways, and have to be recorded with the
others: `en_last_payment` (520), `en_test` (521), `hi_last_payment` (1291) and `hi_test` (1292).
With a pack that lacks them the device plays the notice tone alone, never the words of a real
payment.
