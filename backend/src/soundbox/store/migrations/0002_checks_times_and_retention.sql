-- Version 2: status checks that count only when answered, the time of a payment,
-- and indexes for the background loop (reviews of 25 December 2026).

-- Tries in a row that the gateway did not answer. `status_checks` counts answers only.
ALTER TABLE sales ADD COLUMN status_misses INTEGER NOT NULL DEFAULT 0;
-- What the gateway last answered: pending, paid, closed or unknown. NULL: never asked,
-- or never answered. An EXPIRED sale is known to be unpaid only if this is 'closed'.
ALTER TABLE sales ADD COLUMN status_answer TEXT;

-- When the customer paid, as the gateway says. NULL if it did not say.
ALTER TABLE payments ADD COLUMN paid_at INTEGER;
-- The moment that `age` in sale.paid counts from.
ALTER TABLE outbox ADD COLUMN paid_at INTEGER NOT NULL DEFAULT 0;
UPDATE outbox SET paid_at = created_at;

-- The background loop asks these two questions every second.
CREATE INDEX sales_next_close ON sales (next_close_at) WHERE next_close_at IS NOT NULL;
CREATE INDEX sales_next_status ON sales (next_status_at) WHERE next_status_at IS NOT NULL;
-- A device's newest sales: the sale rate limit, and `closed` in `ready`.
CREATE INDEX sales_by_device ON sales (device_id, created_at);

-- Finding what is old enough to be deleted.
CREATE INDEX payments_with_payer ON payments (received_at) WHERE payer_masked IS NOT NULL;
CREATE INDEX outbox_created ON outbox (created_at);
CREATE INDEX webhook_events_received ON webhook_events (received_at);
