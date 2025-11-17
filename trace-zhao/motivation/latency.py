#!/usr/bin/env python3
import argparse
import re
from collections import defaultdict
from pathlib import Path
from glob import glob

DEFAULT_PATTERN = "new-middle/adoc-evaluation/*200000000-14-17-17/db_log__200000000_uni_rtc0_batchMB_flush_comp_round1_LOG"
REPO_ROOT = Path(__file__).resolve().parents[3]

def resolve_log_path(pattern: str) -> Path:
    """Resolve a log pattern relative to the repo root and return a file path."""
    pattern_path = Path(pattern)
    if not pattern_path.is_absolute():
        pattern_path = REPO_ROOT / pattern_path
    matches = sorted(glob(str(pattern_path)))
    if not matches:
        raise FileNotFoundError(f"No RocksDB log matches pattern: {pattern_path}")
    if len(matches) > 1:
        print(f"Warning: multiple files matched pattern '{pattern_path}', using '{matches[-1]}'")
    return Path(matches[-1])

parser = argparse.ArgumentParser(description="Parse RocksDB latency histograms from LOG files.")
parser.add_argument(
    "log",
    nargs="?",
    default=DEFAULT_PATTERN,
    help="Path or glob pattern to the RocksDB LOG file (default relative to repo root)."
)
args = parser.parse_args()
log_path = resolve_log_path(args.log)

hdr_pat = re.compile(r"^\*\* File Read Latency Histogram")
lvl_pat = re.compile(r"^\*\* Level (\d+) read latency histogram")
count_pat = re.compile(r"Count:\s*(\d+)\s+Average:\s*([\d.]+)\s+StdDev:\s*([\d.]+)")
median_pat = re.compile(r"Min:\s*([\d.]+)\s+Median:\s*([\d.]+)\s+Max:\s*([\d.]+)")
perc_pat = re.compile(r"Percentiles:\s*P50:\s*([\d.]+)\s+P75:\s*([\d.]+)\s+P99:\s*([\d.]+)\s+P99\.9:\s*([\d.]+)\s+P99\.99:\s*([\d.]+)")

def next_nonempty(it):
    for ln in it:
        if ln.strip():
            return ln
    return None

blocks = defaultdict(list)
block_idx = -1
with log_path.open() as fh:
    it = iter(fh)
    for line in it:
        if hdr_pat.match(line):
            block_idx += 1
            continue
        m = lvl_pat.match(line)
        if not m:
            continue
        lvl = int(m.group(1))
        stats = {"block": block_idx, "level": lvl}

        m_count = count_pat.search(next_nonempty(it) or "")
        m_median = median_pat.search(next_nonempty(it) or "")
        m_perc = perc_pat.search(next_nonempty(it) or "")

        if m_count:
            stats.update({"count": int(m_count.group(1)),
                          "avg": float(m_count.group(2)),
                          "stddev": float(m_count.group(3))})
        if m_median:
            stats.update({"min": float(m_median.group(1)),
                          "median": float(m_median.group(2)),
                          "max": float(m_median.group(3))})
        if m_perc:
            stats.update({"p50": float(m_perc.group(1)),
                          "p75": float(m_perc.group(2)),
                          "p99": float(m_perc.group(3)),
                          "p999": float(m_perc.group(4)),
                          "p9999": float(m_perc.group(5))})
        blocks[block_idx].append(stats)

latest = max(blocks)
print(f"Total histogram dumps: {len(blocks)}, latest block: {latest}")
for stat in sorted(blocks[latest], key=lambda e: e['level']):
    print(f"L{stat['level']} avg {stat['avg']:.4f} us, median {stat['median']:.4f} us, "
          f"P99 {stat['p99']:.2f} us, P99.9 {stat['p999']:.2f} us, "
          f"P99.99 {stat['p9999']:.2f} us, count {stat['count']}")
