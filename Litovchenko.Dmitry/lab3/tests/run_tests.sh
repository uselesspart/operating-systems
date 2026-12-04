#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

./build.sh

fail=0
run() {
    echo "== ./concurrent_ds $*"
    ./concurrent_ds "$@" || fail=1
}

run --items 5000 --runs 2
run --test set-common --items 3000 --max-threads 6
run --test set-stress --writers 4 --readers 4 --items 20000
run --test set-writers --writers 8 --items 10000
run --test set-readers --readers 8 --items 10000
for seed in 1 2 3 4 5; do
    run --test set-common --items 2000 --max-threads 4 --seed "$seed"
done
run --test queue-common --items 100000

if ./concurrent_ds --items 0 >/dev/null 2>&1; then echo "FAIL: --items 0 принят"; fail=1; fi
if ./concurrent_ds --test nope >/dev/null 2>&1; then echo "FAIL: неизвестный тест принят"; fail=1; fi

if [ "$fail" -eq 0 ]; then echo "ALL TESTS PASSED"; else echo "TESTS FAILED"; exit 1; fi
