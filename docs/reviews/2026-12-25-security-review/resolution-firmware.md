# Resolution of the security review: the firmware part

*25 December 2026. Belongs to [`README.md`](README.md), the review at commit `c7e01ad`. The backend's part is
not in this file.*

The findings below concern the device. Each was checked in the code first; all are true.

| Finding | Status | What was done | Proof |
|---|---|---|---|
| S-B1 Repeat plays "payment received" for a sale nobody has paid | Done, all three parts | Repeat is ignored while a sale is REQUESTING, SHOWING or CHECKING. It has the notice tone and the words "Last payment". It is forgotten after two minutes, and the screen shows "Last payment", the amount and how long ago. If the voice pack lacks the new clips, the tone is alone | `test_sale.c` (`repeat_key`), `test_announce.c` (`a_repeat_and_a_test_have_another_tone`, `a_missing_mark_leaves_the_tone_alone`), `test_ui.c` (`a_repeat_says_last_payment_and_when`); emulator scenario `sale` |
| S-M1 After a database restore, payments are never announced | Done on the device | `hello.last` tells the server the highest number handled. A number of 0 or above 2^53 − 1 closes the connection and is not stored, so it cannot block the device for ever. The numbering itself is the server's | `test_link.c` (`hello_tells_the_last_number_handled`, `reliable_number_out_of_range_is_not_stored`) |
| S-m1 The development image could be written into the repository | Done | `provision.py dev` and `release` refuse every place inside the repository except `firmware/local/`, also through a link. The README uses `--out local/nvs.bin`. `*.bin` is in `firmware/.gitignore` | `host_tests/py/test_provision.py` |
| S-m6 Nobody checks that the keys are read-protected | Done, not tried on a chip | A release build checks before it opens its storage: Secure Boot on, flash encryption in release mode, KEY3 and KEY4 read-protected. If one is missing, the screen names it and the device does not sell. The release steps in `firmware/README.md` have a read-back step before the first start | `test_lockdown.c` for the rule. **Reading the real eFuses needs a board** |
| S-m7 Simulated payments can reach a real counter | Done on the device | With `cfg.test` every screen of a sale says "TEST", the tone is the notice tone, and the words begin with "Test". Without that clip: the tone alone | `test_sale.c` (`test_gateway_is_marked_everywhere`), `test_ui.c` (`test_is_on_every_screen_of_a_sale`), `test_announce.c`; emulator, all scenarios with a payment |
| S-n1 Old firmware can come back | Done, in the instructions | `firmware/README.md`, "Release builds": when to raise the anti-rollback counter | None possible without a board |
| S-n2 The menu has no PIN | **Not done, on purpose** | An open choice for the owner. Without a PIN, anyone at the keypad can open the Wi-Fi set-up. Nothing in the menu can announce a payment | |
| S-n3 "Cannot be read out" is too strong | Done | `docs/architecture.md`, G5 and section 9: "not by software or over USB" | |

## A fault that the emulator found

The first version of S-m7 was wrong in one case. After a restart the server sends waiting payments before
`ready`, and only `ready` says that the gateway is a test one. So a test payment that waited was announced with
the success tone and the words of a real one. Now nothing is announced before the first `ready` after a start;
it follows a few milliseconds later. Tests: `test_announce.c` (`nothing_is_said_before_the_settings_are_known`),
the random test `test_fuzz.c`, and the emulator's `sale` scenario.

## From the backend's correctness review, device side

`backend/reviews/2026-12-25-correctness/README.md`, findings 3, 4 and 9. The contract is in `docs/protocol.md`.

| Point | Status | Proof |
|---|---|---|
| `sale.closed` with reason `unknown`: "Not confirmed", "Check before you ask again", until a key is pressed | Done | `test_sale.c` (`not_confirmed_stays_until_a_key`), `test_ui.c` (`not_confirmed_is_not_not_paid`) |
| `ready.closed`: the reason of the sale that closed last. A sale that is merely missing is "Not confirmed", never "Not paid" | Done | `test_sale.c` (`ready_tells_how_the_sale_ended`), `test_link.c` (`ready_optional_fields`) |
| "Checking payment" can last 90 seconds, and Cancel works during it | Done | `test_sale.c` (`checking_has_no_time_limit_and_can_be_cancelled`) |
| `age` counts from the payment | Nothing to change on the device | |

An emulator scenario for `unknown` was not written: the runner cannot yet make the mock gateway fail to answer.
