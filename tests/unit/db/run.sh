#!/usr/bin/env bash
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_dir="${1:-$here/../../../build}"
container="mini-wallet-test-db"
port="${MINI_WALLET_TEST_DB_PORT:-55432}"
read -r -a docker <<< "${DOCKER:-docker}"

cleanup() {
    "${docker[@]}" rm -f "$container" >/dev/null 2>&1 || true
}
trap cleanup EXIT

cleanup
"${docker[@]}" run -d --name "$container" \
    -e POSTGRES_USER=wallet \
    -e POSTGRES_PASSWORD=wallet \
    -e POSTGRES_DB=wallet \
    -p "127.0.0.1:$port:5432" \
    --tmpfs /var/lib/postgresql/data \
    postgres:16 >/dev/null

for _ in $(seq 60); do
    if "${docker[@]}" exec "$container" pg_isready -q -h 127.0.0.1 -U wallet -d wallet; then
        ready=1
        break
    fi
    sleep 1
done

if [[ -z "${ready:-}" ]]; then
    echo "Postgres did not become ready" >&2
    "${docker[@]}" logs "$container" >&2
    exit 1
fi

export MINI_WALLET_TEST_DB_URL="postgresql://wallet:wallet@127.0.0.1:$port/wallet"
ctest --test-dir "$build_dir" -L db --output-on-failure
