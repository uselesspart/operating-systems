#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
bash build.sh

check() {
    local worker_limit=$1 elements=$2
    local output
    output=$(timeout 30s ./parallel_sets --elements "$elements" --threads "$worker_limit" --repeats 2)
    grep -Fxq 'Set methods and competing updates OK' <<< "$output"
    grep -Fxq 'lab3 OK' <<< "$output"
    grep -Eq '^fixed[[:space:]]+writers[[:space:]]+OK' <<< "$output"
    grep -Eq '^random[[:space:]]+readers[[:space:]]+OK' <<< "$output"
    local mixed=$((worker_limit * (worker_limit - 1)))
    [[ "$(grep -cE '^(fixed|random)[[:space:]]+mixed[[:space:]]+OK' <<< "$output")" -eq "$mixed" ]]
}

check 2 1
check 4 120
check 6 127

output=$(timeout 30s ./parallel_sets --elements 80 --threads 4 --writers 1 --readers 2 --repeats 2)
[[ "$(grep -cE '^(fixed|random)[[:space:]]+mixed[[:space:]]+OK' <<< "$output")" -eq 4 ]]

# Validate the per-thread timing rows for the restricted matrix.
awk '
    /^(fixed|random) / { expected += $4 + $5 }
    $1 ~ /^[WR][0-9]+$/ {
        if (NF != 3 || $2 !~ /^[0-9]+\.[0-9]+$/ || $3 !~ /^[0-9]+\.[0-9]+$/) exit 1
        observed++
    }
    END { if (!observed || observed != expected) exit 1 }
' <<< "$output"

if command -v taskset >/dev/null; then
    cpu=$(awk '/^Cpus_allowed_list:/{split($2, ids, /[,-]/); print ids[1]}' /proc/self/status)
    output=$(timeout 15s taskset -c "$cpu" ./parallel_sets --threads all --elements 10 --repeats 2)
    [[ $(grep -cE '^(fixed|random) ' <<< "$output") == 4 ]]
    grep -Fxq 'lab3 OK' <<< "$output"
fi

for args in '--threads -1' '--repeats 0' '--elements 12x' '--readers' '--unknown 1'; do
    read -ra argv <<< "$args"
    if ./parallel_sets "${argv[@]}" >/dev/null 2>&1; then
        echo "invalid arguments accepted: $args" >&2
        exit 1
    fi
done
printf 'lab3 tests OK\n'
