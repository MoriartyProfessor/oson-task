#!/usr/bin/env python3
import argparse
import http.client
import json
import os
import sys
from urllib.parse import urlsplit

WALLET_A = os.environ.get("WALLET_A", "00000000-0000-0000-0000-000000000001")
WALLET_B = os.environ.get("WALLET_B", "00000000-0000-0000-0000-000000000002")
MISSING = "ffffffff-ffff-ffff-ffff-ffffffffffff"


def transfer(src, dst, amount):
    body = {"from": src, "amount": amount}
    if dst is not None:
        body["to"] = dst
    return json.dumps(body)


CASES = [
    ("Create wallet", "POST", "/wallets", '{"owner":"998901234567"}', {}),
    ("Create wallet: bad owner format", "POST", "/wallets", '{"owner":"12345"}', {}),
    ("Create wallet: owner is a number", "POST", "/wallets", '{"owner":998901234567}', {}),
    ("Create wallet: missing owner", "POST", "/wallets", "{}", {}),
    ("Create wallet: invalid JSON", "POST", "/wallets", '{"owner":', {}),
    ("Create wallet: empty body", "POST", "/wallets", None, {}),
    ("Create wallet: JSON array", "POST", "/wallets", "[1,2,3]", {}),
    ("Create wallet: body over 1 MB", "POST", "/wallets", "a" * (2 * 1024 * 1024), {}),

    ("Get wallet", "GET", f"/wallets/{WALLET_A}", None, {}),
    ("Get wallet: not found", "GET", f"/wallets/{MISSING}", None, {}),
    ("Get wallet: id is not a UUID", "GET", "/wallets/not-a-uuid", None, {}),
    ("Get wallet: SQL injection in id", "GET", "/wallets/1'%20OR%20'1'='1", None, {}),

    ("Top up", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":150000}', {}),
    ("Top up: zero", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":0}', {}),
    ("Top up: negative", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":-100}', {}),
    ("Top up: fractional", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":1.5}', {}),
    ("Top up: string amount", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":"100"}', {}),
    ("Top up: int64 overflow", "POST", f"/wallets/{WALLET_A}/topup", '{"amount":9223372036854775808}', {}),
    ("Top up: wallet not found", "POST", f"/wallets/{MISSING}/topup", '{"amount":100}', {}),

    ("Transfer", "POST", "/transfers", transfer(WALLET_A, WALLET_B, 50000), {}),
    ("Transfer: insufficient funds", "POST", "/transfers", transfer(WALLET_A, WALLET_B, 999999999999), {}),
    ("Transfer: to same wallet", "POST", "/transfers", transfer(WALLET_A, WALLET_A, 100), {}),
    ("Transfer: zero amount", "POST", "/transfers", transfer(WALLET_A, WALLET_B, 0), {}),
    ("Transfer: missing 'to'", "POST", "/transfers", transfer(WALLET_A, None, 100), {}),
    ("Transfer: recipient not found", "POST", "/transfers", transfer(WALLET_A, MISSING, 100), {}),
    ("Transfer: idempotency key (1st)", "POST", "/transfers", transfer(WALLET_A, WALLET_B, 100), {"Idempotency-Key": "test-key-1"}),
    ("Transfer: idempotency key (2nd)", "POST", "/transfers", transfer(WALLET_A, WALLET_B, 100), {"Idempotency-Key": "test-key-1"}),

    ("History", "GET", f"/wallets/{WALLET_A}/history", None, {}),
    ("History: limit and offset", "GET", f"/wallets/{WALLET_A}/history?limit=2&offset=1", None, {}),
    ("History: negative limit", "GET", f"/wallets/{WALLET_A}/history?limit=-1", None, {}),
    ("History: non-numeric offset", "GET", f"/wallets/{WALLET_A}/history?offset=abc", None, {}),

    ("Unknown path", "GET", "/nope", None, {}),
    ("Wrong method on /wallets", "DELETE", "/wallets", None, {}),
    ("Wrong method on /transfers", "GET", "/transfers", None, {}),
    ("Wrong content type", "POST", "/wallets", '{"owner":"998901234567"}', {"Content-Type": "text/plain"}),
]


def send(host, port, timeout, method, path, body, headers):
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        all_headers = {}
        if body is not None:
            all_headers["Content-Type"] = "application/json"
        all_headers.update(headers)
        conn.request(method, path, body=body.encode() if body is not None else None, headers=all_headers)
        res = conn.getresponse()
        return res.status, res.read().decode(errors="replace")
    finally:
        conn.close()


def preview(text, limit):
    return text if len(text) <= limit else f"{text[:limit]}... ({len(text)} bytes)"


def main():
    parser = argparse.ArgumentParser(description="Send a set of requests to mini-wallet and print the responses.")
    parser.add_argument("--base-url", default=os.environ.get("BASE_URL", "http://localhost:8080"))
    parser.add_argument("--timeout", type=float, default=float(os.environ.get("TIMEOUT", "5")))
    args = parser.parse_args()

    url = urlsplit(args.base_url)
    host, port = url.hostname, url.port or 80

    failed = 0
    for name, method, path, body, headers in CASES:
        print(f"\n=== {name}")
        print(f"> {method} {path}")
        for key, value in headers.items():
            print(f"> {key}: {value}")
        if body is not None:
            print(f"> {preview(body, 200)}")
        try:
            status, text = send(host, port, args.timeout, method, path, body, headers)
            print(f"< {status} {preview(text, 500)}")
        except (OSError, http.client.HTTPException) as exc:
            failed += 1
            print(f"< no response: {type(exc).__name__}: {exc}")

    print(f"\n{len(CASES)} requests sent, {failed} got no HTTP response")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
