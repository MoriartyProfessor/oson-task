#!/usr/bin/env python3
import argparse
import http.client
import json
import os
import sys
import uuid
from urllib.parse import urlsplit

MISSING = "ffffffff-ffff-ffff-ffff-ffffffffffff"


def transfer(src, dst, amount):
    body = {"from": src, "amount": amount}
    if dst is not None:
        body["to"] = dst
    return json.dumps(body)


def cases(wallet_a, wallet_b):
    idempotency_key = f"test-{uuid.uuid4()}"
    return [
        ("Create wallet", 201, "POST", "/wallets", '{"owner":"998901234567"}', {}),
        ("Create wallet: bad owner format", 422, "POST", "/wallets", '{"owner":"12345"}', {}),
        ("Create wallet: owner is a number", 400, "POST", "/wallets", '{"owner":998901234567}', {}),
        ("Create wallet: missing owner", 400, "POST", "/wallets", "{}", {}),
        ("Create wallet: invalid JSON", 400, "POST", "/wallets", '{"owner":', {}),
        ("Create wallet: empty body", 415, "POST", "/wallets", None, {}),
        ("Create wallet: JSON array", 400, "POST", "/wallets", "[1,2,3]", {}),
        ("Create wallet: body over 1 MB", 413, "POST", "/wallets", "a" * (2 * 1024 * 1024), {}),

        ("Get wallet", 200, "GET", f"/wallets/{wallet_a}", None, {}),
        ("Get wallet: not found", 404, "GET", f"/wallets/{MISSING}", None, {}),
        ("Get wallet: id is not a UUID", 404, "GET", "/wallets/not-a-uuid", None, {}),
        ("Get wallet: SQL injection in id", 404, "GET", "/wallets/1'%20OR%20'1'='1", None, {}),

        ("Top up", 200, "POST", f"/wallets/{wallet_a}/topup", '{"amount":150000}', {}),
        ("Top up: zero", 422, "POST", f"/wallets/{wallet_a}/topup", '{"amount":0}', {}),
        ("Top up: negative", 422, "POST", f"/wallets/{wallet_a}/topup", '{"amount":-100}', {}),
        ("Top up: fractional", 400, "POST", f"/wallets/{wallet_a}/topup", '{"amount":1.5}', {}),
        ("Top up: string amount", 400, "POST", f"/wallets/{wallet_a}/topup", '{"amount":"100"}', {}),
        ("Top up: int64 overflow", 400, "POST", f"/wallets/{wallet_a}/topup", '{"amount":9223372036854775808}', {}),
        ("Top up: wallet not found", 404, "POST", f"/wallets/{MISSING}/topup", '{"amount":100}', {}),

        ("Transfer", 201, "POST", "/transfers", transfer(wallet_a, wallet_b, 50000), {}),
        ("Transfer: insufficient funds", 409, "POST", "/transfers", transfer(wallet_a, wallet_b, 999999999999), {}),
        ("Transfer: to same wallet", 422, "POST", "/transfers", transfer(wallet_a, wallet_a, 100), {}),
        ("Transfer: zero amount", 422, "POST", "/transfers", transfer(wallet_a, wallet_b, 0), {}),
        ("Transfer: missing 'to'", 400, "POST", "/transfers", transfer(wallet_a, None, 100), {}),
        ("Transfer: recipient not found", 404, "POST", "/transfers", transfer(wallet_a, MISSING, 100), {}),
        ("Transfer: idempotency key (1st)", 201, "POST", "/transfers", transfer(wallet_a, wallet_b, 100), {"Idempotency-Key": idempotency_key}),
        ("Transfer: idempotency key (2nd)", 201, "POST", "/transfers", transfer(wallet_a, wallet_b, 100), {"Idempotency-Key": idempotency_key}),

        ("History", 200, "GET", f"/wallets/{wallet_a}/history", None, {}),
        ("History: limit and offset", 200, "GET", f"/wallets/{wallet_a}/history?limit=2&offset=1", None, {}),
        ("History: negative limit", 400, "GET", f"/wallets/{wallet_a}/history?limit=-1", None, {}),
        ("History: non-numeric offset", 400, "GET", f"/wallets/{wallet_a}/history?offset=abc", None, {}),

        ("Unknown path", 404, "GET", "/nope", None, {}),
        ("Wrong method on /wallets", 405, "DELETE", "/wallets", None, {}),
        ("Wrong method on /transfers", 405, "GET", "/transfers", None, {}),
        ("Wrong content type", 415, "POST", "/wallets", '{"owner":"998901234567"}', {"Content-Type": "text/plain"}),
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
    failures = []
    responses = {}
    for name, expected, method, path, body, headers in all_cases:
        print(f"\n=== {name}")
        print(f"> {method} {path}")
        for key, value in headers.items():
            print(f"> {key}: {value}")
        if body is not None:
            print(f"> {preview(body, 200)}")
        try:
            status, text = send(host, port, args.timeout, method, path, body, headers)
        except (OSError, http.client.HTTPException) as exc:
            failures.append(f"{name}: no response ({type(exc).__name__}: {exc})")
            print(f"< no response: {type(exc).__name__}: {exc}")
            continue
        print(f"< {status} {preview(text, 500)}")
        responses[name] = text
        if status != expected:
            failures.append(f"{name}: expected {expected}, got {status}")
            print(f"FAIL: expected {expected}")
        else:
            print("ok")

    first = responses.get("Transfer: idempotency key (1st)")
    second = responses.get("Transfer: idempotency key (2nd)")
    if first is not None and second is not None and json.loads(first) != json.loads(second):
        failures.append("Transfer: idempotency key: replay returned a different response")

    print(f"\n{len(all_cases)} requests sent, {len(failures)} failed")
    for failure in failures:
        print(f"  {failure}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
