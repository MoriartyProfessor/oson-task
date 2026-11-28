#!/usr/bin/env python3
import argparse
import http.client
import json
import os
import sys
from urllib.parse import urlsplit

MISSING = "ffffffff-ffff-ffff-ffff-ffffffffffff"


def transfer(src, dst, amount):
    body = {"from": src, "amount": amount}
    if dst is not None:
        body["to"] = dst
    return json.dumps(body)


def cases(wallet_a, wallet_b):
    return [
        ("Create wallet", "POST", "/wallets", '{"owner":"998901234567"}', {}),
        ("Create wallet: bad owner format", "POST", "/wallets", '{"owner":"12345"}', {}),
        ("Create wallet: owner is a number", "POST", "/wallets", '{"owner":998901234567}', {}),
        ("Create wallet: missing owner", "POST", "/wallets", "{}", {}),
        ("Create wallet: invalid JSON", "POST", "/wallets", '{"owner":', {}),
        ("Create wallet: empty body", "POST", "/wallets", None, {}),
        ("Create wallet: JSON array", "POST", "/wallets", "[1,2,3]", {}),
        ("Create wallet: body over 1 MB", "POST", "/wallets", "a" * (2 * 1024 * 1024), {}),

        ("Get wallet", "GET", f"/wallets/{wallet_a}", None, {}),
        ("Get wallet: not found", "GET", f"/wallets/{MISSING}", None, {}),
        ("Get wallet: id is not a UUID", "GET", "/wallets/not-a-uuid", None, {}),
        ("Get wallet: SQL injection in id", "GET", "/wallets/1'%20OR%20'1'='1", None, {}),

        ("Top up", "POST", f"/wallets/{wallet_a}/topup", '{"amount":150000}', {}),
        ("Top up: zero", "POST", f"/wallets/{wallet_a}/topup", '{"amount":0}', {}),
        ("Top up: negative", "POST", f"/wallets/{wallet_a}/topup", '{"amount":-100}', {}),
        ("Top up: fractional", "POST", f"/wallets/{wallet_a}/topup", '{"amount":1.5}', {}),
        ("Top up: string amount", "POST", f"/wallets/{wallet_a}/topup", '{"amount":"100"}', {}),
        ("Top up: int64 overflow", "POST", f"/wallets/{wallet_a}/topup", '{"amount":9223372036854775808}', {}),
        ("Top up: wallet not found", "POST", f"/wallets/{MISSING}/topup", '{"amount":100}', {}),

        ("Transfer", "POST", "/transfers", transfer(wallet_a, wallet_b, 50000), {}),
        ("Transfer: insufficient funds", "POST", "/transfers", transfer(wallet_a, wallet_b, 999999999999), {}),
        ("Transfer: to same wallet", "POST", "/transfers", transfer(wallet_a, wallet_a, 100), {}),
        ("Transfer: zero amount", "POST", "/transfers", transfer(wallet_a, wallet_b, 0), {}),
        ("Transfer: missing 'to'", "POST", "/transfers", transfer(wallet_a, None, 100), {}),
        ("Transfer: recipient not found", "POST", "/transfers", transfer(wallet_a, MISSING, 100), {}),
        ("Transfer: idempotency key (1st)", "POST", "/transfers", transfer(wallet_a, wallet_b, 100), {"Idempotency-Key": "test-key-1"}),
        ("Transfer: idempotency key (2nd)", "POST", "/transfers", transfer(wallet_a, wallet_b, 100), {"Idempotency-Key": "test-key-1"}),

        ("History", "GET", f"/wallets/{wallet_a}/history", None, {}),
        ("History: limit and offset", "GET", f"/wallets/{wallet_a}/history?limit=2&offset=1", None, {}),
        ("History: negative limit", "GET", f"/wallets/{wallet_a}/history?limit=-1", None, {}),
        ("History: non-numeric offset", "GET", f"/wallets/{wallet_a}/history?offset=abc", None, {}),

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


def create_wallet(host, port, timeout):
    status, text = send(host, port, timeout, "POST", "/wallets", '{"owner":"998901234567"}', {})
    if status != 201:
        raise RuntimeError(f"could not create wallet: {status} {text}")
    return json.loads(text)["id"]


def preview(text, limit):
    return text if len(text) <= limit else f"{text[:limit]}... ({len(text)} bytes)"


def main():
    parser = argparse.ArgumentParser(description="Send a set of requests to mini-wallet and print the responses.")
    parser.add_argument("--base-url", default=os.environ.get("BASE_URL", "http://localhost:8080"))
    parser.add_argument("--timeout", type=float, default=float(os.environ.get("TIMEOUT", "5")))
    args = parser.parse_args()

    url = urlsplit(args.base_url)
    host, port = url.hostname, url.port or 80

    try:
        wallet_a = create_wallet(host, port, args.timeout)
        wallet_b = create_wallet(host, port, args.timeout)
    except (OSError, http.client.HTTPException, RuntimeError, ValueError, KeyError) as exc:
        print(f"setup failed: {exc}")
        return 1
    print(f"Using wallets A={wallet_a} B={wallet_b}")

    all_cases = cases(wallet_a, wallet_b)
    failed = 0
    for name, method, path, body, headers in all_cases:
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

    print(f"\n{len(all_cases)} requests sent, {failed} got no HTTP response")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
