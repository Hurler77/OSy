"""External analysis of recorded CSV; not part of C allocator implementation."""
from pathlib import Path
import csv
from collections import defaultdict
from statistics import median

root = Path(__file__).resolve().parent / "results"
with (root / "raw.csv").open(newline="") as f:
    groups = defaultdict(list)
    for row in csv.DictReader(f):
        groups[row["workload"], row["algorithm"]].append(row)
with (root / "summary.csv").open("w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["workload", "algorithm", "trials", "alloc_ns_per_op",
                     "free_ns_per_op", "alloc_min", "alloc_max", "free_min",
                     "free_max", "peak_payload_pct", "live_block_efficiency_pct",
                     "cached_pages_after_free"])
    for (workload, algorithm), rows in sorted(groups.items()):
        alloc = [int(r["alloc_ns"])/int(r["alloc_ops"]) for r in rows]
        free = [int(r["free_ns"])/int(r["free_ops"]) for r in rows]
        payload = [100*int(r["peak_payload"])/int(r["arena_bytes"]) for r in rows]
        block_eff = [100*int(r["peak_payload"])/int(r["peak_reserved"]) for r in rows]
        writer.writerow([workload, algorithm, len(rows), f"{median(alloc):.3f}",
                         f"{median(free):.3f}", f"{min(alloc):.3f}", f"{max(alloc):.3f}",
                         f"{min(free):.3f}", f"{max(free):.3f}", f"{median(payload):.3f}",
                         f"{median(block_eff):.3f}", rows[0]["cached_pages"]])
with (root / "capacity.csv").open(newline="") as f, (root / "capacity_summary.csv").open("w", newline="") as g:
    writer = csv.writer(g)
    writer.writerow(["workload", "algorithm", "count", "payload_pct", "live_block_efficiency_pct"])
    for r in csv.DictReader(f):
        writer.writerow([r["workload"], r["algorithm"], r["count"],
                         f"{100*int(r['payload'])/int(r['arena_bytes']):.3f}",
                         f"{100*int(r['payload'])/int(r['reserved']):.3f}"])
