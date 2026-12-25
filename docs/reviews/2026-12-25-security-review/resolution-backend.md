# Resolution of the security review: the backend part

*25 December 2026. Belongs to [`README.md`](README.md), the review at commit `c7e01ad`. The device's part is in
[`resolution-firmware.md`](resolution-firmware.md). The correctness review has its own file,
[`backend/reviews/2026-12-25-correctness/resolution.md`](../../../backend/reviews/2026-12-25-correctness/resolution.md).*

Every finding was checked in the code first; all are true. Nothing here was tried on a hosting platform, against a
live gateway or with a real device. The changed code has not been reviewed again.

Test files are in `backend/tests/`, source files in `backend/src/soundbox/`.

## 1. Findings

| Finding | Status | What was done | Proof |
|---|---|---|---|
| S-M1 After a restore, payments are confirmed but never announced | Done | The next message number is the larger of (last + 1) and (the time in milliseconds). This happens for each message, not only at start-up. `hello.last` tells the server a device's highest number; if that is ahead, the server logs `link.numbers_behind` and continues above it. The restore steps are in `backend/README.md` | `test_message_numbers.py` (8 tests), `test_backup.py` (`test_a_restored_file_works_after_the_old_wal_is_gone`) |
| S-M2 One device that stops reading halts the checks for every shop | Done | (1) A send has 10 s; then the connection is cut off, not closed politely (`transport.py`). The same happens when the keepalive fails. (2) A pass starts jobs and waits for no device and no gateway. (3) The same question gets one answer per second, and a session may send 10 frames per second after a burst of 100 | `test_slow_and_stuck.py` (`test_a_device_that_does_not_read_is_cut_off_and_holds_up_nobody`, `test_a_silent_device_is_really_gone_after_the_keepalive`, `test_the_same_question_gets_one_answer_a_second`, `test_too_many_frames_are_read_slowly_and_none_is_lost`) |
| S-M3 Unfinished requests take the backend offline and block a restart | Done in the server. The proxy is a condition of deployment | A body has 10 s (answer 408). A whole request has 15 s from the start of the connection, also if it comes byte by byte. Of the unfinished requests the newest 200 are kept, and of the waiting handshakes 200, 20 per address. A shutdown takes 10 s at most | `test_slow_and_stuck.py` (the six tests under "requests that never end"), `test_handshake.py` (`test_the_oldest_unfinished_handshake_makes_room_for_a_new_one`, `test_unfinished_handshakes_are_limited_in_total`), `test_process.py` (`test_an_unfinished_request_does_not_hold_up_a_restart`) |
| S-M4 The handshake limit locks out honest devices | Done | `hello` is always read and the proof always checked. The limit only chooses the answer to a failure (4429 or 4401). `*` is refused in production and gone from `.env.example`. `SOUNDBOX_TRUSTED_PROXIES` takes the address from the right-hand end of the header. IPv6 is counted by /64 | `test_handshake.py` (`test_over_the_address_limit_only_failures_are_told_to_back_off`, `test_an_attacker_behind_the_proxy_cannot_name_a_shops_address`, `test_the_client_address_comes_from_our_own_proxy`, `test_failures_are_counted_per_network_that_one_customer_has`), `test_config.py` (`test_production_refuses_to_trust_every_proxy`) |
| S-m2 A production QR without an amount is accepted | Done, except the payee | Exactly one `am`, equal to the sale's amount, and `cu=INR`. The payee is not checked: nobody knows yet what Cashfree puts there (section 2) | `test_cashfree.py` (`test_production_wants_one_amount_in_rupees` and the test of wrong amounts) |
| S-m3 Disabling a device does not end its connection | Done | Each pass (one per second) closes the sessions of disabled devices with 4401 | `test_slow_and_stuck.py` (`test_a_disabled_device_is_disconnected_within_a_pass`) |
| S-m4 A device can write control characters to the operator's terminal | Done | `fw` may hold printable ASCII only, or the handshake is malformed (4400). `soundboxctl` writes every character that is not printable as an escape, for old rows and for shop names | `test_handshake.py` (the list of malformed `hello` messages), `test_cli.py` (`test_a_listing_shows_control_characters_and_does_not_send_them`) |
| S-m5 One device can fill the disk | Done | An `ota.result` counts only for the version on offer, and the last 20 per device are kept. Frames per second: see S-M2 | `test_slow_and_stuck.py` (`test_firmware_reports_cannot_fill_the_disk`) |
| S-m7 Simulated payments can reach a real counter | Done | In production neither `SOUNDBOX_GATEWAYS` nor `merchant add --gateway` has a default, and `mock` needs `SOUNDBOX_ALLOW_MOCK=1` as well. `cfg.test` is true for the mock gateway and for a gateway's sandbox | `test_config.py` (`test_production_has_no_default_gateway`, `test_production_refuses_the_mock_gateway_without_a_second_setting`), `test_cli.py` (`test_production_has_no_default_gateway_and_refuses_the_mock`), `test_process.py` (the simulator prints "TEST") |
| S-m8 No way to replace a master key | Done | `soundboxctl master-key rotate --new-key-file <file>`: with the server stopped, all keys in one transaction. The cost that remains is in architecture section 9: after a leak of database **and** key the devices need new boards | `test_backup.py` (four tests, one kills the process half-way) |
| S-n4 Container images are named by tag | **Open** | Section 3 | |
| S-n5 `device add` prints the key by default | Done | One of `--key-out`, `--key-file` or `--show-key` must be given | `test_cli.py` (`test_the_new_key_is_only_shown_when_asked_for`) |
| Section 10: no check for known vulnerabilities | **Open** | Section 3 | |

**Before and after.** The findings S-M1 and S-m2 have proofs in the correctness review; they fail on `c7e01ad` and
pass now. The new tests for the others use settings that the old code does not have, so they cannot run there. For
those the review's own measurements are the "before".

## 2. Where this differs from the review

- **S-M1:** the review says to raise the number at registration and at each start. It is done for each message
  instead. Then a database that is put back under a running server, or a clock that is corrected later, is covered too.
- **S-M2, "store first, then send from a task per session":** there is no task per session. Sending is a task per
  message burst, with one lock per session, and nothing waits for it.
- **S-m2, the payee:** checking `pa` needs a known value. Decide this when the first production QR has been seen: store
  the payee per shop and compare it.
- **S-M3:** what a hosting platform's proxy does with unfinished requests is still unknown. `backend/README.md`,
  "Behind a proxy", states what is needed.

## 3. Open, with the design already decided

| Item | What to do |
|---|---|
| S-n4 Image digests | In `backend/Containerfile`, write `python:3.13-slim@sha256:...` (two places, the same digest) and `ghcr.io/astral-sh/uv:0.13.5@sha256:...`. Use the digest of the multi-platform index, so that the image still builds on other processors. Keep the tag in front for people. Then build once and run the three checks in `backend/README.md`, "Container": the image has not been built since the fixes. Digests do not get security updates by themselves, so renew them together with the monthly check below |
| Scheduled dependency check | A job in `.github/workflows/tests.yml`, or a file of its own, that runs `uv audit` in `backend/` once a week (`schedule`) and on request (`workflow_dispatch`), with `contents: read` only and the actions pinned by commit like the others. It must not run on every push: a newly published weakness would then block work that has nothing to do with it. Run it once by hand and put the complete output, the date and the uv version into this folder |
| Notice when the job fails | A failed scheduled job on GitHub is mailed to the last person who changed the schedule. Check that this is somebody who reads it |

Not started: neither has a half-made change in the tree.

## 4. For the owner

- **Host in India** for real payments, backups included. Which host is still open (architecture 5.7).
- **Number of proxies** in front of the server depends on that choice, and so does what the proxy does with
  unfinished requests.
- **Somebody must see the log lines of level `ERROR`** and a failing `/healthz`. There is no alerting.
- **Where the master key and the backups are kept:** two different places.
