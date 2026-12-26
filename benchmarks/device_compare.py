"""Compare untimed-kernel builds by elapsed process time, checking ordered results."""
import argparse
import csv
import os
from pathlib import Path
import runpy
from types import SimpleNamespace

common = runpy.run_path(str(Path(__file__).with_name("post_scan.py")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("cpu", "gpu", "output"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--count", type=int, default=4096)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--repeat", type=int, default=2)
    parser.add_argument("--stress", action="store_true",
                        help="run only Standard Continents, using auto with a short tail")
    args = parser.parse_args()
    os.environ.pop("CIVSEED_GPU_TIMING", None)
    profiles = common["PROFILES"] + [("mirror", "tiny", "paititi", 0),
                                     ("continents", "standard", "none", 0)]
    if args.stress:
        profiles = [("continents", "standard", "paititi", 0)]
        args.count = 65537
        args.repeat = 1
    with args.output.open("x", newline="") as out:
        writer = csv.writer(out)
        writer.writerow("map size wonder rivers count threads batch backend seconds rate".split()
                        + common["COUNTERS"] + "sha256 feature_maps placement_maps placement_rejected trial".split())
        for profile in profiles:
            reference, data, counts = common["scan"](args, profile, "cpu")
            writer.writerow(reference + [0, 0, 0, 1])
            versions = [("optimized", args.gpu)]
            if args.baseline:
                versions.insert(0, ("baseline", args.baseline))
            for trial in range(1, args.repeat + 1):
                for label, exe in versions:
                    config = SimpleNamespace(**vars(args))
                    config.gpu = exe
                    diagnostics = {}
                    backend = "auto" if args.stress and label == "optimized" else "device"
                    row, hits, rejected = common["scan"](config, profile, backend, diagnostics)
                    if label == "optimized" and diagnostics["device_maps"] != args.count:
                        raise ValueError("expected a complete GPU run")
                    if (hits, rejected) != (data, counts):
                        raise ValueError(f"scan mismatch: {profile} {label} {trial}")
                    row[7] = label if backend != "auto" else backend
                    writer.writerow(row + [trial])
                    out.flush()
                    print(*profile, trial, label, round(row[9]), "seeds/s", flush=True)
                versions.reverse()


if __name__ == "__main__":
    main()
