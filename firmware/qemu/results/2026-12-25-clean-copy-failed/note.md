# Failed run of 25 December 2026, and why

This run used firmware built from a clean copy of the repository. It stopped at power cut 8 of the `sale` scenario:
"announced 1 times, number stored: False". The scenarios after `sale` did not run.

**The device was right, the test was wrong.** The test took "stored" from the log line `message N stored`. In this cut the
power went after the write to flash and before that line came out.

| Evidence | Where |
| --- | --- |
| The last cut has `ANNOUNCE ... 3900 paise` and no "stored" line after it | `sale.log`, end |
| Message number 11, the one of that payment, is in the flash, written once | `message-numbers-in-flash.txt`, read from the flash image kept by the runner |
| The backend got the acknowledgement 9 seconds after it made the message, so only after the restart | `outbox` table of the run: made 1798163181, acknowledged 1798163190 |

So the payment was announced once, its number was safe, and the repeat after the restart was recognised and acknowledged
without a second announcement.

**Change:** at start-up the device now prints the number it reads from the flash, and the test judges by that.
