"""Collect D3D11 GPU stage timestamps independently of wall-clock scan runs."""
import argparse
import csv
import os
from pathlib import Path
import runpy

scan = runpy.run_path(str(Path(__file__).with_name("post_scan.py")))["scan"]
stages = "landmass layers ridges terrain index continent volcano river feature wonder placement".split()
profiles = [("lakes", "tiny"), ("lakes", "standard"), ("continents", "standard"),
            ("archipelago", "standard"), ("pangaea", "standard"), ("inland-sea", "standard")]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gpu", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--baseline", type=Path, help="older executable with the same timestamp diagnostics")
    parser.add_argument("--count", type=int, default=4096)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--repeat", type=int, default=2)
    args = parser.parse_args()
    builds = [("optimized", args.gpu)]
    if args.baseline:
        builds.insert(0, ("baseline", args.baseline))
    os.environ["CIVSEED_GPU_TIMING"] = "1"
    with args.output.open("x", newline="") as out:
        w = csv.writer(out)
        w.writerow(["map", "size", "count", "batch", "trial", "build", "windows",
                    *[key + "_us" for key in stages], "sha256"])
        for script, size in profiles:
            expected = None
            for trial in range(1, args.repeat + 1):
                for build, exe in builds:
                    args.gpu = exe
                    stats = {}
                    row, data, counts = scan(args, (script, size, "paititi", 0), "device", stats)
                    if stats["gpu_disjoint"] or not stats["gpu_windows"]:
                        raise ValueError("invalid timestamp window")
                    if expected is not None and expected != (data, counts):
                        raise ValueError(f"scan mismatch: {script} {size} {build} {trial}")
                    expected = data, counts
                    us = [stats["gpu_us_" + key] for key in stages]
                    w.writerow([script, size, args.count, args.batch, trial, build, stats["gpu_windows"],
                                *us, row[-4]])
                    out.flush()
                    print(script, size, trial, build, round(sum(us) / args.count, 2), "us/seed", flush=True)
                builds.reverse()


if __name__ == "__main__":
    main()
