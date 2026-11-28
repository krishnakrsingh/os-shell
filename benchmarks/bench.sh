#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"
OS_SHELL="$ROOT_DIR/bin/os-shell"
OUT_CSV="$SCRIPT_DIR/results.csv"
RUNS=100

if [ ! -x "$OS_SHELL" ]; then
    echo "Error: $OS_SHELL not built. Run 'make' first." >&2
    exit 1
fi

echo "shell,spawn_latency_ms,peak_rss_kb,pipeline_time_ms,pipeline_throughput_mbps,iterations" > "$OUT_CSV"

bench_shell() {
    local label="$1"
    local bin="$2"

    # 1. Command spawn latency (/bin/true x 100)
    local t0 t1 elapsed_ns spawn_ms
    t0=$(date +%s%N)
    for _ in $(seq 1 "$RUNS"); do
        "$bin" -c "/bin/true" >/dev/null 2>&1
    done
    t1=$(date +%s%N)
    elapsed_ns=$((t1 - t0))
    spawn_ms=$(awk -v ns="$elapsed_ns" -v n="$RUNS" 'BEGIN { printf "%.3f", (ns / 1000000.0) / n }')

    # 2. Peak RSS memory footprint (KB) via GNU time -f "%M"
    local rss_sum=0 rss_val peak_rss_kb
    for _ in $(seq 1 "$RUNS"); do
        rss_val=$(/usr/bin/time -f "%M" "$bin" -c "/bin/true" 2>&1 >/dev/null | tr -dc '0-9')
        rss_val=${rss_val:-0}
        rss_sum=$((rss_sum + rss_val))
    done
    peak_rss_kb=$(awk -v s="$rss_sum" -v n="$RUNS" 'BEGIN { printf "%.1f", s / n }')

    # 3. 3-stage pipeline throughput (50 MB via dd | cat | wc -c, 100 iterations)
    local p0 p1 p_ns pipe_ms pipe_mbps
    p0=$(date +%s%N)
    for _ in $(seq 1 "$RUNS"); do
        "$bin" -c "dd if=/dev/zero bs=1M count=50 status=none | cat | wc -c" >/dev/null 2>&1
    done
    p1=$(date +%s%N)
    p_ns=$((p1 - p0))
    pipe_ms=$(awk -v ns="$p_ns" -v n="$RUNS" 'BEGIN { printf "%.3f", (ns / 1000000.0) / n }')
    pipe_mbps=$(awk -v ms="$pipe_ms" 'BEGIN { printf "%.1f", 50.0 / (ms / 1000.0) }')

    printf "%-10s | spawn: %7s ms | rss: %7s KB | 50MB pipe: %7s ms (%8s MB/s)\n" \
        "$label" "$spawn_ms" "$peak_rss_kb" "$pipe_ms" "$pipe_mbps"
    echo "$label,$spawn_ms,$peak_rss_kb,$pipe_ms,$pipe_mbps,$RUNS" >> "$OUT_CSV"
}

echo "Running benchmarks ($RUNS iterations per metric)..."
bench_shell "os-shell" "$OS_SHELL"
bench_shell "sh"       "/bin/sh"
bench_shell "bash"     "/bin/bash"
echo "Saved raw results to $OUT_CSV"
