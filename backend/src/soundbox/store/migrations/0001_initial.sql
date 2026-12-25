-- Version 1: the tables of docs/architecture.md section 5.3.
-- Amounts are whole paise. Times are Unix seconds.

CREATE TABLE merchants (
    id          INTEGER PRIMARY KEY,
    name        TEXT    NOT NULL CHECK (length(name) BETWEEN 1 AND 32),
    gateway     TEXT    NOT NULL,
    min_amount  INTEGER NOT NULL CHECK (min_amount >= 100),
    max_amount  INTEGER NOT NULL CHECK (max_amount <= 10000000),
    sale_ttl    INTEGER NOT NULL CHECK (sale_ttl > 0),
    lang        TEXT    NOT NULL DEFAULT 'en' CHECK (lang IN ('en', 'hi', 'en+hi')),
    enabled     INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0, 1)),
    created_at  INTEGER NOT NULL,
    CHECK (min_amount <= max_amount)
) STRICT;

CREATE TABLE devices (
    id           TEXT    PRIMARY KEY CHECK (length(id) = 16),
    merchant_id  INTEGER NOT NULL REFERENCES merchants (id),
    -- K_dev under the master key: AES-256-GCM, the device ID bound in.
    key_enc      BLOB    NOT NULL,
    enabled      INTEGER NOT NULL DEFAULT 1 CHECK (enabled IN (0, 1)),
    -- The number the next reliable message to this device will carry.
    next_msg     INTEGER NOT NULL DEFAULT 1 CHECK (next_msg >= 1),
    fw           TEXT,
    last_seen    INTEGER,
    last_status  TEXT,
    created_at   INTEGER NOT NULL
) STRICT;

CREATE TABLE sales (
    id                 TEXT    PRIMARY KEY,
    device_id          TEXT    NOT NULL REFERENCES devices (id),
    ref                TEXT    NOT NULL CHECK (length(ref) = 16),
    amount             INTEGER NOT NULL CHECK (amount > 0),
    state              TEXT    NOT NULL CHECK (
        state IN ('OPEN', 'PAID', 'EXPIRED', 'CANCELLED', 'FAILED', 'PAID_LATE')
    ),
    gateway            TEXT    NOT NULL,
    gateway_ref        TEXT,
    -- NULL while the gateway is still being asked for the QR.
    upi                TEXT,
    upi_bytes          INTEGER,
    created_at         INTEGER NOT NULL,
    expires_at         INTEGER NOT NULL,
    closed_at          INTEGER,
    paid_at            INTEGER,
    -- Work left for `reconcile` after a sale closes unpaid.
    qr_closed_at       INTEGER,
    close_attempts     INTEGER NOT NULL DEFAULT 0,
    next_close_at      INTEGER,
    status_checks      INTEGER NOT NULL DEFAULT 0,
    next_status_at     INTEGER,
    -- A retried sale.create can't create a second sale.
    UNIQUE (device_id, ref)
) STRICT;

-- One open sale per device, enforced by the database itself.
CREATE UNIQUE INDEX sales_one_open_per_device ON sales (device_id) WHERE state = 'OPEN';
-- A gateway reference names one sale.
CREATE UNIQUE INDEX sales_gateway_ref ON sales (gateway, gateway_ref)
    WHERE gateway_ref IS NOT NULL;
CREATE INDEX sales_state_expiry ON sales (state, expires_at);

CREATE TABLE payments (
    id                  INTEGER PRIMARY KEY,
    gateway             TEXT    NOT NULL,
    gateway_payment_id  TEXT    NOT NULL,
    gateway_ref         TEXT,
    amount              INTEGER NOT NULL,
    payer_masked        TEXT,
    sale_id             TEXT REFERENCES sales (id),
    device_id           TEXT REFERENCES devices (id),
    kind                TEXT    NOT NULL CHECK (
        kind IN ('sale', 'late', 'extra', 'mismatch', 'orphan')
    ),
    source              TEXT    NOT NULL CHECK (source IN ('webhook', 'status')),
    received_at         INTEGER NOT NULL,
    -- A payment counts once.
    UNIQUE (gateway, gateway_payment_id)
) STRICT;

CREATE TABLE webhook_events (
    id           INTEGER PRIMARY KEY,
    gateway      TEXT    NOT NULL,
    event_id     TEXT    NOT NULL,
    -- The raw body is not kept, only its SHA-256 (architecture section 10).
    body_sha256  TEXT    NOT NULL,
    received_at  INTEGER NOT NULL,
    outcome      TEXT    NOT NULL,
    -- A repeated notification is recognised.
    UNIQUE (gateway, event_id)
) STRICT;

CREATE TABLE outbox (
    device_id   TEXT    NOT NULL REFERENCES devices (id),
    msg         INTEGER NOT NULL CHECK (msg >= 1),
    -- The message without `msg` and `age`; both are added when it is sent.
    payload     TEXT    NOT NULL,
    sale_id     TEXT REFERENCES sales (id),
    created_at  INTEGER NOT NULL,
    acked_at    INTEGER,
    PRIMARY KEY (device_id, msg)
) STRICT, WITHOUT ROWID;

-- At most one firmware version is on offer at a time.
CREATE TABLE firmware_offer (
    id          INTEGER PRIMARY KEY CHECK (id = 1),
    version     TEXT    NOT NULL,
    url         TEXT    NOT NULL,
    sha256      TEXT    NOT NULL CHECK (length(sha256) = 64),
    size        INTEGER NOT NULL CHECK (size > 0),
    created_at  INTEGER NOT NULL
) STRICT;

CREATE TABLE ota_results (
    id           INTEGER PRIMARY KEY,
    device_id    TEXT    NOT NULL REFERENCES devices (id),
    version      TEXT    NOT NULL,
    ok           INTEGER NOT NULL CHECK (ok IN (0, 1)),
    detail       TEXT    NOT NULL,
    received_at  INTEGER NOT NULL
) STRICT;
