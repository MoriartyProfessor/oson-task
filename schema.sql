BEGIN;

CREATE TABLE wallets (
    id          UUID        PRIMARY KEY DEFAULT gen_random_uuid(),
    owner       TEXT        NOT NULL,
    balance     BIGINT      NOT NULL DEFAULT 0,
    created_at  TIMESTAMPTZ NOT NULL DEFAULT now(),

    CONSTRAINT wallets_owner_format     CHECK (owner ~ '^998[0-9]{9}$'),
    CONSTRAINT wallets_balance_non_neg  CHECK (balance >= 0)
);

CREATE INDEX wallets_owner_idx ON wallets (owner);

CREATE TABLE transfers (
    id           UUID        PRIMARY KEY DEFAULT gen_random_uuid(),
    from_wallet  UUID        NOT NULL REFERENCES wallets (id),
    to_wallet    UUID        NOT NULL REFERENCES wallets (id),
    amount       BIGINT      NOT NULL,
    idempotency_key TEXT     UNIQUE,
    created_at   TIMESTAMPTZ NOT NULL DEFAULT now(),

    CONSTRAINT transfers_amount_positive CHECK (amount > 0),
    CONSTRAINT transfers_distinct_wallets CHECK (from_wallet <> to_wallet),
    CONSTRAINT transfers_idempotency_key_length
        CHECK (char_length(idempotency_key) BETWEEN 1 AND 255)
);

CREATE TABLE history_book (
    id             BIGSERIAL   PRIMARY KEY,
    wallet_id      UUID        NOT NULL REFERENCES wallets (id),
    kind           TEXT        NOT NULL,
    amount         BIGINT      NOT NULL,
    balance_after  BIGINT      NOT NULL,
    transfer_id    UUID        REFERENCES transfers (id),
    created_at     TIMESTAMPTZ NOT NULL DEFAULT now(),

    CONSTRAINT history_book_kind_valid
        CHECK (kind IN ('topup', 'transfer_in', 'transfer_out')),
    
    CONSTRAINT history_book_amount_sign CHECK (
        (kind = 'transfer_out' AND amount < 0) OR
        (kind IN ('topup', 'transfer_in') AND amount > 0)
    ),
    CONSTRAINT history_book_transfer_ref CHECK ((kind = 'topup') = (transfer_id IS NULL)),
    CONSTRAINT history_book_balance_after_non_neg CHECK (balance_after >= 0)
);

CREATE INDEX history_book_wallet_id_idx ON history_book (wallet_id, id DESC);

COMMIT;
