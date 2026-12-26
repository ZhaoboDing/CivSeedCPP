"""Interleave before/after processes, checking every CSV byte and stage count."""
import argparse
import csv
from pathlib import Path
import random

import runpy

# The optional embeddable Python runtime omits the script folder from sys.path.
shared = runpy.run_path(str(Path(__file__).with_name("post_scan.py")))
scan, PROFILES, COUNTERS = (shared[key] for key in ("scan", "PROFILES", "COUNTERS"))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for key in ("old_cpu", "old_gpu", "new_cpu", "new_gpu", "output"):
        ap.add_argument(key, type=Path)
    ap.add_argument("--threads", type=int, default=16)
    ap.add_argument("--count", type=int, default=4096)
    ap.add_argument("--repeat", type=int, default=2)
    ap.add_argument("--batch", type=int, default=256)
    args = ap.parse_args()
    builds = {"before": (args.old_cpu, args.old_gpu), "after": (args.new_cpu, args.new_gpu)}
    choices = [(build, b) for build in builds for b in ("cpu", "terrain", "pipeline")]
    order = random.Random(112)
    with args.output.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("map size wonder minimum count threads batch backend seconds rate".split()
                        + COUNTERS + ["sha256", "trial", "build"])
        for profile in PROFILES:
            expected = None
            order.shuffle(choices)
            for trial in range(1, args.repeat + 1):
                rows = {}
                for build, backend in choices:
                    args.cpu, args.gpu = builds[build]
                    row, output, rejected = scan(args, profile, backend)
                    if expected is None:
                        expected = output, rejected
                    if expected != (output, rejected):
                        raise ValueError(f"mismatch at {profile} {build} {backend}")
                    rows[build, backend] = row
                for key in sorted(rows):
                    writer.writerow(rows[key] + [trial, key[0]])
                f.flush()
                print(trial, *profile,
                      *(round(rows[v,b][9]) for b in ("cpu","terrain","pipeline") for v in builds),
                      flush=True)
                choices.reverse()


if __name__ == "__main__":
    main()
