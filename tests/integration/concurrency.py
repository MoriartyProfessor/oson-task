#!/usr/bin/env python3
import argparse
import http.client
import json
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from urllib.parse import urlsplit


class Client:
    def __init__(self, host, port, timeout):
        self.host = host
        self.port = port
        self.timeout = timeout

    def request(self, method, path, body=None):
        conn = http.client.HTTPConnection(self.host, self.port, timeout=self.timeout)
        try:
            headers = {}
            payload = None
            if body is not None:
                headers["Content-Type"] = "application/json"
                payload = json.dumps(body).encode()
            conn.request(method, path, body=payload, headers=headers)
            res = conn.getresponse()
            return res.status, res.read().decode(errors="replace")
        finally:
            conn.close()

    def expect(self, expected, method, path, body=None):
        status, text = self.request(method, path, body)
        if status != expected:
            raise RuntimeError(f"{method} {path}: expected {expected}, got {status} {text}")
        return json.loads(text)


def setup_wallet(client, balance):
    wallet = client.expect(201, "POST", "/wallets", {"owner": "998901234567"})["id"]
    client.expect(200, "POST", f"/wallets/{wallet}/topup", {"amount": balance})
    return wallet


def balance_of(client, wallet):
    return client.expect(200, "GET", f"/wallets/{wallet}")["balance"]


def history_total(client, wallet):
    total = 0
    offset = 0
    while True:
        page = client.expect(200, "GET", f"/wallets/{wallet}/history?limit=100&offset={offset}")
        items = page["items"]
        total += sum(item["amount"] for item in items)
        if len(items) < 100:
            return total
        offset += 100


def main():
    parser = argparse.ArgumentParser(description="Run concurrent A<->B transfers against mini-wallet and check that money is conserved.")
    parser.add_argument("--base-url", default=os.environ.get("BASE_URL", "http://localhost:8080"))
    parser.add_argument("--timeout", type=float, default=float(os.environ.get("TIMEOUT", "10")))
    parser.add_argument("--workers", type=int, default=16)
    parser.add_argument("--transfers", type=int, default=1000)
    parser.add_argument("--amount", type=int, default=7)
    parser.add_argument("--balance", type=int, default=1000)
    args = parser.parse_args()

    url = urlsplit(args.base_url)
    client = Client(url.hostname, url.port or 80, args.timeout)

    try:
        wallet_a = setup_wallet(client, args.balance)
        wallet_b = setup_wallet(client, args.balance)
    except (OSError, http.client.HTTPException, RuntimeError, ValueError, KeyError) as exc:
        print(f"setup failed: {exc}")
        return 1
    print(f"Using wallets A={wallet_a} B={wallet_b}")
    print(f"Sending {args.transfers} transfers of {args.amount} with {args.workers} workers")

    def transfer(i):
        forward = i % 2 == 0
        src, dst = (wallet_a, wallet_b) if forward else (wallet_b, wallet_a)
        try:
            status, text = client.request("POST", "/transfers", {"from": src, "to": dst, "amount": args.amount})
        except (OSError, http.client.HTTPException) as exc:
            return forward, None, f"{type(exc).__name__}: {exc}"
        return forward, status, text

    started = time.monotonic()
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        results = list(pool.map(transfer, range(args.transfers)))
    elapsed = time.monotonic() - started

    failures = []
    forward_ok = 0
    backward_ok = 0
    insufficient = 0
    for forward, status, text in results:
        if status == 201:
            if forward:
                forward_ok += 1
            else:
                backward_ok += 1
        elif status == 409:
            insufficient += 1
        else:
            failures.append(f"{status}: {text[:200]}")

    print(f"Done in {elapsed:.2f}s: {forward_ok} A->B, {backward_ok} B->A, {insufficient} insufficient funds, {len(failures)} unexpected")

    try:
        final_a = balance_of(client, wallet_a)
        final_b = balance_of(client, wallet_b)
        history_a = history_total(client, wallet_a)
        history_b = history_total(client, wallet_b)
    except (OSError, http.client.HTTPException, RuntimeError, ValueError, KeyError) as exc:
        print(f"final check failed: {exc}")
        return 1

    expected_a = args.balance + (backward_ok - forward_ok) * args.amount
    expected_b = args.balance + (forward_ok - backward_ok) * args.amount
    print(f"Balances: A={final_a} B={final_b} total={final_a + final_b}")

    if final_a + final_b != 2 * args.balance:
        failures.append(f"total changed: {final_a + final_b} != {2 * args.balance}")
    if final_a != expected_a or final_b != expected_b:
        failures.append(f"balances do not match successful transfers: expected A={expected_a} B={expected_b}")
    if history_a != final_a or history_b != final_b:
        failures.append(f"history does not add up to balance: A={history_a} B={history_b}")
    if forward_ok + backward_ok == 0:
        failures.append("no transfer succeeded")

    if failures:
        print(f"\nFAIL: {len(failures)} problem(s)")
        for failure in failures[:20]:
            print(f"  {failure}")
        return 1
    print("\nOK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
