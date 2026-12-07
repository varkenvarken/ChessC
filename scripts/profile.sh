#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."

depth="${1:-8}"
positions="${2:-benchmarks/benchmark.positions}"

if ! command -v perf >/dev/null 2>&1; then
    echo "error: perf is not installed or is not available in PATH" >&2
    exit 1
fi

if [[ ! -f "$positions" ]]; then
    echo "error: benchmark positions file not found: $positions" >&2
    exit 1
fi

perf_paranoid="$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo unknown)"
if [[ "$perf_paranoid" == "4" ]]; then
    echo "warning: perf_event_paranoid=4 blocks PMU events inside this container" >&2
    echo "         Set the host sysctl or add perf capabilities, then rebuild the dev container." >&2
fi

profile_flags="-O2 -g -fno-omit-frame-pointer -std=c11 -Wall -Wextra -Wpedantic"

make -B benchmark \
    CFLAGS="$profile_flags" \
    DEPTH="$depth" \
    POSITIONS="$positions"

echo
echo "Running perf stat at depth $depth..."
perf stat -- ./build/benchmark "$depth" "$positions"

echo
echo "Recording perf profile at depth $depth..."
perf record --no-buildid-mmap -F 997 -g -- ./build/benchmark "$depth" "$positions"

echo
echo "Top symbols:"
perf report --stdio --sort=dso,symbol
