#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare a fixed set of individual solves. Never run deals concurrently."""
import argparse
import csv
import math
import statistics
import subprocess
from pathlib import Path


def collect(binary, workers, repeat, directory):
    rows = []
    for suits in range(1, 5):
        for exposed in (False, True):
            args = [binary, "--deals", "1-2" if exposed else "1-4", "--suits", str(suits),
                    "--workers", str(workers), "--repeat", str(repeat)]
            if exposed:
                args.append("--face-up")
            data = subprocess.check_output(args, text=True)
            name = f"{binary.name}-{workers}-{suits}-{'up' if exposed else 'down'}.csv"
            (directory / name).write_text(data)
            rows.extend(csv.DictReader(data.splitlines()))
    if len(rows) != 24 * repeat:
        raise RuntimeError("incomplete run")
    return rows


def summarize(rows):
    wall = sorted(float(row["wall_ms"]) for row in rows)
    mean = statistics.mean(wall)
    p95 = wall[math.ceil(.95 * len(wall)) - 1]
    cpu = statistics.mean(float(row["cpu_ms"]) for row in rows)
    peak = max(int(row["rss_kib"]) for row in rows) / 1024
    wins = sum(row["status"] == "won" for row in rows)
    return mean, statistics.median(wall), p95, cpu, peak, wins


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=Path("build-solver"))
    parser.add_argument("--out", type=Path, default=Path("build-solver/comparison"))
    parser.add_argument("--repeat", type=int, default=1)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    print("engine,workers,mean_ms,median_ms,p95_ms,cpu_ms,max_mib,wins,speedup,efficiency")
    reference = {}
    fields = "status path generated unique expanded depth".split()
    for engine in ("baseline", "exact", "bench"):
        for workers in ((1, 2, 4, 6, 8) if engine == "bench" else (1,)):
            rows = collect(args.bin / engine, workers, args.repeat, args.out)
            mean, median, p95, cpu, peak, wins = summarize(rows)
            scaling = ","
            if engine == "bench":
                if workers == 1:
                    serial = mean
                scaling = f"{serial / mean:.3f},{serial / mean / workers:.3f}"
            print(f"{engine},{workers},{mean:.2f},{median:.2f},{p95:.2f},{cpu:.2f},{peak:.2f},{wins},{scaling}", flush=True)
            for row in rows:
                key = tuple(row[k] for k in ("suits", "face_up", "deal"))
                if engine == "exact":
                    reference.setdefault(key, row)
                if engine != "baseline":
                    for field in fields:
                        if row[field] != reference[key][field]:
                            raise RuntimeError(f"{key} {workers} workers: {field} differs from control")


if __name__ == "__main__":
    main()
