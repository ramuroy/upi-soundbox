# Correctness review of the backend

*25 December 2026. Independent: the reviewer did not write this code. Reviewed and tested: commit
`c7e01ad`, all of `backend/src` and `backend/tests`. Security was reviewed separately.*

## Verdict

**Not ready for real money. Sound enough for the mock demo.**

- The core is right. One payment is counted once, with the right amount, in every order and race
  that was tried. No float touches an amount.
- What fails is what happens around it: after a restored backup, after a long outage, and in the
  words the shopkeeper gets when the gateway has not decided yet.
- The worst fault: after a backup is restored or a device is registered again, the device silently
  swallows confirmed payments and then says "Not paid".

| Grade | New | Known already | Meaning |
|---|---|---|---|
| Blocker | 0 | 1 (finding 1) | Fix before any real payment |
| Major | 4 | 0 | A payment can be lost from the records or wrongly reported in a failure that will happen |
| Minor | 8 | 1 (finding 12) | Needs a rare moment, or causes trouble without wrong money |
| Note | 5 | 0 | Worth knowing |

"Known already" means that it had been reported before this review was handed in. Both are kept here
because they have proofs.

Every blocker, major and minor finding has a failing test here. Notes say how far each was checked.

## Run the proofs

In `backend/`:

```sh
PYTHONPATH=tests uv run pytest -p conftest reviews/2026-12-25-correctness/proof_*.py
```

Each test states what should happen, so all of them fail today. The normal test run does not
collect them. When a finding is fixed, its test can move to `tests/`. The exception is
`proof_backup.py`: it shows that a method is unsafe, so it keeps failing.

---

## Blocker

### 1. After a restore or a new registration, the device swallows payments (known already)

- **Where:** `sales/ledger.py:427-433` and `store/migrations/0001_initial.sql:24` (numbers start at
  1), `cli.py:117-141` (`device add` cannot set the number), `link/server.py:361-363` (the
  acknowledgement is believed), `sales/service.py:119` (no answer to Cancel on a paid sale).
- **Sequence:**
  1. A device has handled message 500 and keeps that number for good. A factory reset keeps it too.
  2. The database is restored from a backup in which its next number is 400. Or it is lost, and the
     device is registered in a new one with `device add --id --key-file`. The next number is then 1.
  3. A customer pays. The server sends `sale.paid` with a number the device has passed.
  4. The device acknowledges it and ignores it, as protocol section 6 tells it to. The firmware has
     the same rule (`sb_link.c:727`; read, not run).
- **Effect:** the server records the sale as paid and the message as delivered. The device says
  nothing and still shows the QR. Cancel gets no answer. After the next reconnect the screen says
  **"Not paid"**. The customer has paid and is asked to pay again. This goes on for every payment
  until the numbers catch up: 100 payments in the first case, 500 in the second. No log line shows it.
- **Fix:** number from the clock, never backwards: `msg = max(next_msg, now)` in `_enqueue`. A later
  number is then always higher, also in a new database. Change protocol section 6 from "go up by 1"
  to "go up". Both proofs pass with this one line changed. Also answer Cancel on a paid sale by
  sending its `sale.paid` again.
- **Proof:** `proof_message_numbers.py` (2 tests).

## Major

### 2. An unanswered status check counts as a check, so a payment can be lost for good

- **Where:** `reconcile.py:88-92` and `126-138`, `config.py:62`.
- **Sequence:** the server cannot reach the gateway for 80 minutes, so notifications cannot get in
  either. The checks at expiry, 10 minutes and 60 minutes all fail and all count. Cashfree stops
  repeating a notification after 42 minutes. Nobody asks again.
- **Shorter route:** the server is down for two hours. At start one check is left for a cancelled
  sale. One error from the gateway uses it up.
- **Effect:** the customer has paid and the gateway holds the money. The backend has no payment, no
  alert and no log line that says it gave up. `soundboxctl` has no command to ask again.
- **Fix:** count a check only when the gateway answered. After no answer, try again with growing
  gaps for some days. Log an error when giving up. Add `soundboxctl sale check <id>`.
- **Proof:** `proof_status_checks.py`, first two tests.

### 3. A payment of hours ago is spoken as one of now

- **Where:** `sales/ledger.py:370-379` (looks at the state, not at the time), `link/server.py:187`
  (`age` counts from when the backend learned of it), `gateways/base.py:77-85` and
  `gateways/cashfree.py:400-412` (the gateway's payment time is dropped).
- **Sequence:** a customer pays, the server goes down, and comes back three hours later. The first
  pass finds the payment and sends `late: false, age: 0`.
- **Effect:** the speaker says "Received one hundred twenty five rupees and fifty paise" three hours
  late. The customer at the counter at that moment can leave without paying. Protocol section 6
  forbids voice after 600 seconds for this reason.
- **Fix:** add the payment time to `PaymentEvent` (Cashfree sends `payment_time`), store it, and
  count `age` from it. Say so in protocol section 5.2.
- **Proof:** `proof_wrong_words.py`, first test.

### 4. The device says "Not paid" when the gateway says "pending" or says nothing

- **Where:** `reconcile.py:86-93`. The state in the answer is never read, and no answer is treated
  as "not paid".
- **Sequence A:** with Cashfree the countdown ends 30 seconds before the payment attempt does. A
  customer who types the PIN in that time is `PENDING`. The server closes the sale at once.
- **Sequence B:** the customer has paid, the notification is lost and the status call fails.
- **Effect:** the screen says "Not paid: expired". In A, "Late payment received" follows moments
  later. In B it follows after 10 or 60 minutes, or never (finding 2). A customer who is asked again
  pays twice, and refunds are manual. This breaks guarantee G6.
- **Fix:** close as unpaid only when the gateway says that it was not paid. If it is pending, ask
  once more when the attempt has ended. If there is no answer, close with a new reason `unknown`,
  shown as "Not confirmed, check before you ask again". That needs a protocol and firmware change.
- **Note:** an existing test expects today's behaviour
  (`test_status_failure_does_not_block_expiry_and_never_marks_paid`), and so does architecture
  section 5.4. This is a design decision to reopen, not a slip.
- **Proof:** `proof_wrong_words.py`, second and third tests.

### 5. The backup method in the README can give a damaged copy

- **Where:** `backend/README.md:357-358`, "Back up the database file together with its `-wal` file".
- **Sequence:** copy the database file; payments go on and SQLite moves the `-wal` into the database
  and starts it afresh; copy the `-wal` file.
- **Effect:** the copy fails its integrity check. With SQLite's default settings it could not be read
  at all ("database disk image is malformed"). It is noticed on the day it is needed, and then
  every sale and device key is gone.
- **Fix:** add `soundboxctl backup <file>`, built on `sqlite3.Connection.backup`, and name it in the
  README. The same test passes with that method. Copying the files is safe only with the server
  stopped. Fix finding 1 first, or a good restore causes it.
- **Proof:** `proof_backup.py`.

## Minor

### 6. A payment that the last check found can be lost by a stop

- **Where:** `reconcile.py:128-132`, also `90-92`.
- **Sequence:** the check is booked as done in one transaction and its result is stored in the next.
  The process stops, or the second write fails, between the two.
- **Effect:** as finding 2, but it needs a lost notification and a stop within milliseconds. At
  expiry the payment is only delayed to the next check.
- **Fix:** store the payments and book the check in one transaction.
- **Proof:** `proof_status_checks.py`, third test.

### 7. A clock that is set back stops a device from selling

- **Where:** `reconcile.py:72` with `store/queries.py:178-183`; `sales/ledger.py:443-447`.
- **Sequence A:** the process dies while it waits for a QR, and its clock was an hour fast. After the
  restart that sale lies in the future, so it is never failed. Every new sale is refused with `busy`
  for an hour. Another restart does not help.
- **Sequence B:** the clock is put back by half an hour. All sales since then count as "in the last
  minute", and the device is refused with `rate`.
- **Fix:** at start-up fail every sale without a QR, whatever its time. In the rate limit, count only
  sales between `now - window` and `now`.
- **Proof:** `proof_clock_and_dates.py`, first two tests.

### 8. Slow gateway calls for one shop hold up all shops

- **Where:** `reconcile.py:97-99` and `126-132`. Closings and late checks run one after another, up
  to 8 seconds each, in the same loop that expires sales.
- **Sequence:** ten shops cancel while the gateway's close call hangs. An eleventh sale runs out.
- **Effect:** the eleventh shop sees "Checking payment…" for ten timeouts, 80 seconds with the real
  setting. Each closing is tried three times. Cancel still works on the device.
- **Fix:** run them side by side with a limit, as `_expire_due_sales` does, and apart from expiry.
- **Proof:** `proof_reconcile_load.py`, first test.

### 9. "Not paid" flashes up when a payment lands during a reconnect

- **Where:** `link/server.py:306-310`. The outbox is read first and the open sale afterwards.
- **Effect:** a payment stored in between gives `ready` without a sale. The device shows "Not paid",
  then "Paid" a moment later. The announcement is right.
- **Fix:** read both in one transaction.
- **Proof:** `proof_wrong_words.py`, fourth test.

### 10. The payment list shows the wrong Indian day and names no time zone

- **Where:** `cli.py:38-39`. The container sets no time zone, so it uses UTC.
- **Effect:** a payment at 02:30 on 26 December is listed as 21:00 on 25 December. Sales between
  midnight and 05:30 fall on the day before. The lists also stop at 50 rows without saying so
  (`cli.py:265` and `269`; read, not tested), so adding up a listed day can come out short.
- **Fix:** always print Indian time and write `IST`. Print "50 of 312 shown". There is no daily
  total yet; one should use the same rule.
- **Proof:** `proof_clock_and_dates.py`, third test.

### 11. A full disk turns status checks into polling, and the health check stays green

- **Where:** `reconcile.py:89-90`, `app.py:111-114`.
- **Sequence:** the check cannot be booked, so the next pass asks again, every second, for every sale
  that is due. The design allows three checks per sale.
- **Effect:** it can use up the gateway's rate limit just when it is needed. `/healthz` answers `ok`
  although nothing can be stored. No payment is lost: the notification gets a 500 and is counted when
  it is repeated. That was also tried on a real full 3 MB disk.
- **Fix:** remember in memory when a sale was last asked about. Let `/healthz` fail when the last
  good pass is too old.
- **Proof:** `proof_reconcile_load.py`, second test.

### 12. A production QR without an amount is accepted (known already)

- **Where:** `gateways/cashfree.py:223-225`. A wrong amount is refused; a missing one is not.
- **Effect:** the customer's app would ask for the amount, as with a printed sticker. A typing
  mistake becomes a mismatch and a manual refund. What a production QR holds is not known yet.
- **Fix:** require exactly one `am`, equal to the sale's amount.
- **Proof:** `proof_cashfree.py`, first test.

### 13. The background loop reads every sale ever made, every second

- **Where:** `store/queries.py:186-201`. `next_close_at` and `next_status_at` have no index.
- **Effect:** each pass blocks the only database thread, and payments wait behind it. Measured on a
  busy PC: 70 ms at 100,000 sales, 380 ms at 500,000, 1.1 s at a million.
- **Fix:** a migration with two partial indexes (`WHERE next_close_at IS NOT NULL`, and the same for
  `next_status_at`).
- **Proof:** `proof_reconcile_load.py`, last test.

### 14. A second server on the same database is not refused, and hides payments

- **Where:** `app.py:43-48`. The rule "one process" is written down but not enforced.
- **Sequence:** a host starts the new server before it stops the old one. The device is still
  connected to the old one, and the notification reaches the new one.
- **Effect:** the payment is stored, but the device hears nothing until it reconnects. The new server
  also fails sales that are waiting for a QR in the old one.
- **Fix:** hold an exclusive lock on a file beside the database, and refuse to start without it. A
  flush of every connected device's outbox every few seconds would also cover any missed send.
- **Proof:** `proof_two_servers.py`.

## Notes

| # | Point | How far checked |
|---|---|---|
| 15 | `--ttl 90` gives a 60-second countdown with Cashfree, so the status check comes at 60 s. `cli.py:26-28` says NPCI allows the first at 90 s. Raise the minimum to 120 for this gateway. | Failing test: `proof_cashfree.py`, second test |
| 16 | A payment stored as `orphan` stays one, even if a later status check names its sale. No real way into this was found: the QR is shown only after its reference is stored. | Tested with a forced state |
| 17 | A server clock over 5 minutes slow, or over an hour fast, refuses every Cashfree notification. From 10 seconds fast, Cashfree should refuse every QR (its limit is 180 s, we ask for 170). Watch the clock on the host. | Read, not tested |
| 18 | Nothing deletes old `outbox` and `webhook_events` rows. A million sales with their messages took 614 MB. | Measured |
| 19 | Fees or offers that make `payment_amount` differ from the order amount would turn good payments into mismatches. | Suspected only |

## Checked and found right

| Area | What was tried |
|---|---|
| Amounts | Whole paise everywhere. Cashfree's rupees are read as exact decimals and written from paise |
| One payment, one count | 100 sales in 25 random runs: three copies of each notification against status check, cancel, expiry and reconnect. Each was counted, queued and announced once |
| Payment that does not fit | Cancelled, expired, replaced, already paid, other amount: each gets the kind that architecture 5.5 gives |
| Two payments for one QR | The second is stored as `extra` and announced as late |
| Notification and status query together | One database thread and the unique key settle it |
| Notification before the order is stored | Cannot happen in the normal flow (note 16) |
| Transactions | Each payment, its sale and its message are one `BEGIN IMMEDIATE`. After a failed commit no transaction stays open |
| Process killed | Between commit and send, and in a burst (the project's own tests) |
| Device reconnects while the old link looks alive | Old link cut without a close: the new one got the payment and `ready` in 0.06 s |
| Outbox order | Numbers are given inside the transaction, and older messages go first |
| Background tasks | An error in one pass or one sale does not stop the loop |
| Gateway errors | A timeout, a 5xx or a bad answer ends as a failed sale, never as a stuck or paid one |
| Migrations | A migration that fails half-way leaves the old schema whole and works when repeated |

The project's own tests: 774 passed and 2 failed in one full run on a heavily loaded PC
(`test_kill_in_the_middle_of_a_burst_loses_nothing_and_doubles_nothing` and
`test_background_loop_expires_sales_without_being_asked`). Both passed three times out of three when
run alone, so load is the likely cause. The reason for the first failure was not captured.

## Not checked

- Cashfree itself, sandbox or production. Everything here ran against the mock and the recordings.
- The firmware was read where it matters, not run.
- Power loss. Only killed processes and failed writes.
- Many devices at once.
