# Resolution of the correctness review

*25 December 2026. Belongs to [`README.md`](README.md), the review at commit `c7e01ad`. The security review has its
own file, [`resolution-backend.md`](../../../docs/reviews/2026-12-25-security-review/resolution-backend.md).*

Every finding was checked in the code first; all are true. The changed code has not been reviewed again, and it has
met no live gateway and no real device.

## 1. Findings

The tests are in `backend/tests/`. "Proof" names the review's own test under its new place, and new tests beside it.

| Finding | Status | What was done | Proof |
|---|---|---|---|
| 1 After a restore the device swallows payments | Done | `msg = max(last + 1, time in milliseconds)` in `sales/ledger.py`, `_enqueue`. `hello.last` shows a clash; the server continues above it. Cancel on a paid sale sends its `sale.paid` again | `test_message_numbers.py` |
| 2 An unanswered check counts as a check | Done | Only an answer counts. Without one: again after 5 s, then after 1, 2, 4 ... minutes, at most every 6 hours, 21 times, about 3 days. Then the error `sale.never_checked`. New command `soundboxctl sale check <id>` | `test_status_checks.py`, `test_cli.py` (two tests of `sale check`) |
| 3 A payment of hours ago is spoken as one of now | Done | `PaymentEvent.paid_at` is the gateway's own time, stored with the payment. `age` counts from it. A time without a zone is not used | `test_told_the_truth.py`, first test; `test_cashfree.py` (`test_the_payment_time_is_read_with_its_zone`) |
| 4 "Not paid" when the gateway says "pending" or nothing | Done | `expired` only after the answer "not paid". Pending: asked once more after 30 s. Still pending, or no answer: closed as `unknown` | `test_told_the_truth.py`, `test_status_checks.py` |
| 5 The backup method can give a damaged copy | Done | `soundboxctl backup <file>`; the README has the restore steps and warns against copying by hand | `test_backup.py` |
| 6 A found payment can be lost by a stop | Done | The payments and the booking of the check are one transaction (`record_check`) | `test_status_checks.py`, third test |
| 7 A clock that is set back stops a device | Done | At start every sale without a QR is failed. The rate limit looks only between `now - window` and `now` | `test_clock.py`, first two tests |
| 8 Slow calls for one shop hold up all | Done | A job per piece of work. Expiries (32 at once) are apart from closings and late checks (8 at once) | `test_slow_and_stuck.py`, first test |
| 9 "Not paid" flashes up during a reconnect | Done | Outbox, open sale and last closed sale are read in one transaction. `ready.closed` gives the reason | `test_told_the_truth.py`, the three `ready` tests and `test_a_sale_the_server_does_not_mention_is_not_called_unpaid` |
| 10 Wrong Indian day, silent cut at 50 rows | Done | Always Indian time with `IST`. "50 of 312 shown" | `test_clock.py`, third test; `test_cli.py` (`test_a_cut_listing_says_so`) |
| 11 A full disk turns checks into polling | Done | Work that could not be stored waits 60 s. `/healthz` answers 503 when the last good pass is older than 60 s | `test_slow_and_stuck.py`, second and third tests |
| 12 A production QR without an amount | Done | See S-m2 in the security resolution | `test_cashfree.py` |
| 13 The loop reads every sale ever made | Done | Partial indexes in migration `0002` | `test_slow_and_stuck.py`, `test_a_pass_does_not_read_every_sale_ever_made` |
| 14 A second server is not refused | Done, without the extra flush | An exclusive lock on `<database>.lock`; the second server exits with the reason. The periodic flush that the review also suggests was not added: with one server nothing else can store a payment | `test_backup.py` (`test_a_second_server_on_the_same_database_refuses_to_start`), `test_process.py` (`test_a_second_server_on_the_same_database_exits`) |
| 15 `--ttl 90` with Cashfree | Done | The shortest is 120 for this gateway | `test_cli.py` (`test_the_shortest_sale_depends_on_the_gateway`) |
| 16 An `orphan` stays one | **Not done** | Section 3 | |
| 17 The server's clock | Done as text | `backend/README.md`, "The clock" | |
| 18 Nothing deletes old rows | Done | Once a day, in batches of 500, for everything older than `SOUNDBOX_RETENTION_DAYS` (400, at least 366): payer names are removed, acknowledged messages and handled notifications deleted. Sales and amounts stay | `test_retention.py` |
| 19 Fees or offers that change `payment_amount` | **Not done** | Section 3 | |

**The proofs.** All 20 were run again on `c7e01ad` on 25 December 2026: 20 failed, as the review says. Rewritten for
the new interfaces they are in `backend/tests/` and pass. The `proof_*.py` files here stay as they were handed in.
They use the old interfaces, so they are not expected to run on the present code.

**The whole test suite** on the changed tree: 885 passed in 216 s, 25 December 2026, on a busy PC. `ruff check` and
`ruff format --check` are clean. The project has no type checker.

## 2. Choices made here

- **At most three answered checks per sale.** The review and NPCI's rule leave room for reading. With the answer "not
  paid": when the countdown ends, and 10 minutes and 1 hour after closing. With "pending": when the countdown ends, 30
  seconds later, and 10 minutes after closing.
- **A sale can stay in "Checking payment" for about 90 seconds** in the worst case. Cancel works all the time.
- **The gateway says "paid" but names no payment that fits:** the sale closes as `unknown`, not as `expired`.
- **Messages that wait in a backup keep their old numbers.** They were made before the backup, so a device that has
  passed them has heard them.
- **`payment_time` of Cashfree is when the attempt began.** The time it was completed is only in the status API, and
  is used when it is there. The difference is seconds to three minutes.
- **Two tests that failed under load** (named at the end of the review) were changed. The burst test now goes on
  paying until the process is dead, so the kill always lands in the middle. The other one waits longer.

## 3. Open, with the design already decided

| Item | What to do |
|---|---|
| `tools/fault_injection.py` does not fit the code any more | It finds each fault by the text of a line. 11 of 58 no longer match: "unacked not re-sent on connect", "ready before the re-sent messages", "older session not closed", "address rate limit off", "device rate limit off", "sale rate limit off", "webhook size limit off", "device told before... not told at all", "expiry without the status check", "device handles a message twice", "device acks before storing". Give each the new line. Then add faults for the new rules: number not from the clock, unanswered check counted, `unknown` told as `expired`, deadline of a request off, send limit off, lock not taken, `*` accepted, payer not removed. Run all, and write the results to a **new** file beside `tests/fault-injection-results.txt`, which stays |
| Note 16, orphans | Not trivial: `record_check` would have to move a stored payment to its sale, change its kind and tell the device, in a case that nobody can produce. Do it only if a real gateway sends a notification before its order call has returned. The payment is stored and flagged either way |
| Note 19, fees and offers | Needs a real Cashfree account to see. Until then such a payment is a mismatch alert, not a silent error. If it happens: compare the order's amount and store both amounts |
| Load | Nobody has measured how many devices one process carries |
| An emulator scenario for `unknown` | The mock gateway needs a switch that makes its status call fail, settable from outside in dev mode only |
