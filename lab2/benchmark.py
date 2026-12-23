"""Repeatable external benchmark: Python only orchestrates C runs."""
import argparse
import csv
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parent


def cpu_count():
    if hasattr(os, "sched_getaffinity"):
        return len(os.sched_getaffinity(0))
    return os.cpu_count() or 1


def default_threads(cpus):
    if cpus < 5:
        raise ValueError("Need >= 5 available logical CPUs for four distinct smaller counts.")
    small = sorted({1, 2, cpus // 2, cpus - 1})
    for n in range(1, cpus):
        if len(small) >= 4:
            break
        if n not in small:
            small.append(n)
            small.sort()
    large = sorted({max(32, cpus * 2), max(128, cpus * 4), 1024})
    if len(large) != 3 or large[-1] > 1024 or large[0] <= cpus:
        raise ValueError("Choose valid --threads (maximum 1024) for this CPU count.")
    return small[:4] + [cpus] + large


def measure(n, pattern, threads):
    cmd = [str(ROOT / "timsort"), "--size", str(n), "--pattern", pattern,
           "--seed", "123456789"]
    cmd += ["--seq"] if threads == 0 else ["--threads", str(threads)]
    p = subprocess.run(cmd, text=True, capture_output=True, check=True, timeout=180)
    if "OK" not in p.stdout.splitlines():
        raise RuntimeError(p.stdout + p.stderr)
    return int(next(x.split("=")[1] for x in p.stdout.splitlines()
                    if x.startswith("TIME_NS=")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default="results_local")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--threads", type=int, nargs="+")
    parser.add_argument("--sizes", type=int, nargs=2, default=[1000000, 8000000])
    args = parser.parse_args()
    if args.repeats < 1:
        parser.error("--repeats must be positive")
    cpus = cpu_count()
    counts = args.threads or default_threads(cpus)
    if any(not 1 <= p <= 1024 for p in counts) or len(set(counts)) != len(counts):
        parser.error("thread counts must be distinct and in 1..1024")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    cases = [(args.sizes[0], "random"), (args.sizes[1], "random"),
             (args.sizes[1], "runs")]
    with (out / "environment.txt").open("w") as f:
        f.write(f"OS: {platform.platform()}\nLogical CPUs available: {cpus}\n")
        if Path("/proc/cpuinfo").exists():
            model = next((s for s in Path("/proc/cpuinfo").read_text().splitlines()
                          if s.startswith("model name")), None)
            f.write(f"{model}\n")
        cc = subprocess.run(["cc", "--version"], capture_output=True, text=True)
        f.write(cc.stdout.splitlines()[0] + "\n")
        f.write("Seed: 123456789\n")
        f.write(f"Repeats: {args.repeats}\n")
        f.write(f"Thread counts: {counts}\n")
        f.write("CLOCK_MONOTONIC; timed sorting including pool lifecycle; no observation pause.\n")
    rng = random.Random(2026)
    with (out / "raw.csv").open("w", newline="") as raw, \
         (out / "summary.csv").open("w", newline="") as summary:
        rw, sw = csv.writer(raw), csv.writer(summary)
        rw.writerow(["size", "pattern", "mode", "threads", "repeat", "time_ns"])
        sw.writerow(["size", "pattern", "mode", "threads", "median_ms",
                     "speedup", "efficiency_percent"])
        for n, pattern in cases:
            times = {p: [] for p in [0, *counts]}
            for rep in range(1, args.repeats + 1):
                order = list(times)
                rng.shuffle(order)
                for p in order:
                    ns = measure(n, pattern, p)
                    times[p].append(ns)
                    rw.writerow([n, pattern, "seq" if p == 0 else "par",
                                 p or 1, rep, ns])
                    raw.flush()
                    print(f"{n} {pattern} {'seq' if p == 0 else 'par'} "
                          f"P={p or 1} repeat={rep}: {ns / 1e6:.3f} ms",
                          flush=True)
            base = statistics.median(times[0])
            for p in times:
                ns = statistics.median(times[p])
                speed = base / ns
                sw.writerow([n, pattern, "seq" if p == 0 else "par", p or 1,
                             f"{ns / 1e6:.6f}", f"{speed:.6f}",
                             f"{100 * speed / (p or 1):.6f}"])
            summary.flush()


if __name__ == "__main__":
    main()
