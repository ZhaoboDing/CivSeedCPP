"""Time CPU, terrain, pipeline, resident and device builds and verify every CSV byte."""
import argparse
import csv
from pathlib import Path
import random
import runpy

common = runpy.run_path(str(Path(__file__).with_name("post_scan.py")))
scan = common["scan"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cpu", "gpu", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--count", type=int, default=4096)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--repeat", type=int, default=2)
    parser.add_argument("--device", action="store_true", help="compare CPU, resident and device only")
    args = parser.parse_args()
    rng = random.Random(618)
    backends = (["cpu", "resident", "device"] if args.device else
                ["cpu", "terrain", "pipeline", "resident"])
    order = backends.copy()
    with args.output.open("x", newline="") as f:
        w = csv.writer(f)
        w.writerow("map size wonder minimum count threads batch backend seconds rate".split()
                   + common["COUNTERS"] + "sha256 feature_maps placement_maps placement_rejected trial".split())
        profiles = common["PROFILES"] + [("mirror", "tiny", "paititi", 0),
                                          ("continents", "standard", "none", 0)]
        for profile in profiles:
            rng.shuffle(order)
            expected = None
            for trial in range(1, args.repeat + 1):
                results = {}
                for backend in order:
                    row, data, counts = scan(args, profile, backend)
                    if expected is not None and expected != (data, counts):
                        raise ValueError(f"output mismatch: {profile} {backend} {trial}")
                    expected = data, counts
                    if backend not in ("resident", "device"):
                        row.extend([0, 0, 0])
                    results[backend] = row
                for backend in backends:
                    w.writerow(results[backend] + [trial])
                f.flush()
                print(trial, *profile, *(round(results[b][9]) for b in backends), flush=True)
                order.reverse()


if __name__ == "__main__":
    main()
