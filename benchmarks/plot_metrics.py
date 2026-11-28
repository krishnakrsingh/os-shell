#!/usr/bin/env python3
"""Generate dark-themed benchmark comparison charts from benchmarks/results.csv."""

import csv
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


def load_results(csv_path):
    rows = []
    with open(csv_path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            rows.append({
                "shell": row["shell"],
                "spawn_latency_ms": float(row["spawn_latency_ms"]),
                "peak_rss_kb": float(row["peak_rss_kb"]),
                "pipeline_time_ms": float(row["pipeline_time_ms"]),
                "pipeline_throughput_mbps": float(row["pipeline_throughput_mbps"]),
                "iterations": int(row["iterations"]),
            })
    return rows


def style_axes(ax, title, ylabel):
    ax.set_facecolor("#161b22")
    ax.set_title(title, color="#f0f6fc", fontsize=12, fontweight="bold", pad=12)
    ax.set_ylabel(ylabel, color="#c9d1d9", fontsize=10)
    ax.tick_params(colors="#c9d1d9", labelsize=10)
    ax.grid(axis="y", linestyle="--", linewidth=0.6, color="#30363d", alpha=0.8)
    ax.set_axisbelow(True)
    for spine in ("top", "right"):
        ax.spines[spine].set_visible(False)
    for spine in ("bottom", "left"):
        ax.spines[spine].set_color("#30363d")


def add_value_labels(ax, bars, fmt):
    max_h = max((b.get_height() for b in bars), default=1.0)
    for bar in bars:
        h = bar.get_height()
        ax.text(
            bar.get_x() + bar.get_width() / 2.0,
            h + max_h * 0.02,
            fmt.format(h),
            ha="center",
            va="bottom",
            color="#f0f6fc",
            fontsize=9.5,
            fontweight="bold",
        )
    ax.set_ylim(0, max_h * 1.18)


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    root_dir = os.path.dirname(script_dir)
    csv_path = os.path.join(script_dir, "results.csv")
    out_dir = os.path.join(root_dir, "docs", "screenshots")
    os.makedirs(out_dir, exist_ok=True)

    rows = load_results(csv_path)
    shells = [r["shell"] for r in rows]
    colors = ["#3fb950" if s == "os-shell" else "#58a6ff" if s == "sh" else "#bc8cff" for s in shells]
    iters = rows[0]["iterations"] if rows else 100

    # Chart 1: Spawn Latency & Peak RSS
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.8), facecolor="#0d1117")
    b1 = ax1.bar(shells, [r["spawn_latency_ms"] for r in rows], color=colors, width=0.52, edgecolor="#30363d")
    style_axes(ax1, f"Command Spawn Latency (/bin/true x{iters})", "Mean Latency (ms, lower is better)")
    add_value_labels(ax1, b1, "{:.2f} ms")

    b2 = ax2.bar(shells, [r["peak_rss_kb"] for r in rows], color=colors, width=0.52, edgecolor="#30363d")
    style_axes(ax2, f"Peak RSS Memory Footprint (x{iters})", "Peak RSS (KB, lower is better)")
    add_value_labels(ax2, b2, "{:.0f} KB")

    fig.suptitle("os-shell vs POSIX Shells: Latency & Memory Footprint", color="#f0f6fc", fontsize=14, fontweight="bold", y=0.98)
    fig.tight_layout(rect=[0, 0, 1, 0.93])
    fig.savefig(os.path.join(out_dir, "latency_rss_comparison.png"), dpi=160, facecolor="#0d1117")
    plt.close(fig)

    # Chart 2: 3-Stage 50 MB Pipeline Throughput
    fig, ax = plt.subplots(figsize=(7.5, 4.8), facecolor="#0d1117")
    b3 = ax.bar(shells, [r["pipeline_throughput_mbps"] for r in rows], color=colors, width=0.48, edgecolor="#30363d")
    style_axes(ax, f"3-Stage Pipeline Throughput (50 MB dd | cat | wc -c, x{iters})", "Throughput (MB/s, higher is better)")
    add_value_labels(ax, b3, "{:.0f} MB/s")
    fig.tight_layout()
    fig.savefig(os.path.join(out_dir, "pipeline_throughput.png"), dpi=160, facecolor="#0d1117")
    plt.close(fig)

    # Chart 3: Combined 3-Panel Summary Dashboard
    fig, axes = plt.subplots(1, 3, figsize=(14.5, 4.8), facecolor="#0d1117")
    b_a = axes[0].bar(shells, [r["spawn_latency_ms"] for r in rows], color=colors, width=0.52, edgecolor="#30363d")
    style_axes(axes[0], "Spawn Latency (ms)", "ms (lower is better)")
    add_value_labels(axes[0], b_a, "{:.2f}")

    b_b = axes[1].bar(shells, [r["peak_rss_kb"] for r in rows], color=colors, width=0.52, edgecolor="#30363d")
    style_axes(axes[1], "Peak RSS Memory (KB)", "KB (lower is better)")
    add_value_labels(axes[1], b_b, "{:.0f}")

    b_c = axes[2].bar(shells, [r["pipeline_throughput_mbps"] for r in rows], color=colors, width=0.52, edgecolor="#30363d")
    style_axes(axes[2], "50 MB Pipeline Throughput", "MB/s (higher is better)")
    add_value_labels(axes[2], b_c, "{:.0f}")

    fig.suptitle(f"os-shell Capstone Performance Summary ({iters} Runs Each)", color="#f0f6fc", fontsize=14, fontweight="bold", y=0.98)
    fig.tight_layout(rect=[0, 0, 1, 0.92])
    fig.savefig(os.path.join(out_dir, "summary_dashboard.png"), dpi=160, facecolor="#0d1117")
    plt.close(fig)
    print(f"Generated charts in {out_dir}")


if __name__ == "__main__":
    main()
