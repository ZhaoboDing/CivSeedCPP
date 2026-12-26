"""Validate recorded matrix runs and print a compact per-profile timing table."""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import runpy
from statistics import median

API = runpy.run_path(str(Path(__file__).with_name("profile_matrix.py")))


def load(path):
    runs = defaultdict(dict)
    with path.open(newline="") as f:
        for row in csv.DictReader(f):
            key = row["map"], row["size"]
            name = row["requested"]
            if name in runs[key]:
                raise ValueError(f"duplicate {key} {name}")
            runs[key][name] = row
    return runs


def combine(*paths):
    runs = defaultdict(dict)
    for path in paths:
        for key, rows in load(path).items():
            for name, row in rows.items():
                if name in runs[key]:
                    raise ValueError(f"duplicate {key} {name}")
                runs[key][name] = row
    return runs


def check(runs, profiles, backends):
    if set(runs) != set(profiles):
        raise ValueError("missing or extra profile")
    for key, rows in runs.items():
        if not set(backends).issubset(rows):
            raise ValueError(f"missing backend {key}")
        outcomes = {tuple(r[c] for c in ("first", "count", "threads", "batch", "sha256", "matched", "rejected"))
                    for r in rows.values()}
        if len(outcomes) != 1:
            raise ValueError(f"inconsistent scan {key}")
        for name, r in rows.items():
            if name != "auto" and name != r["actual"]:
                raise ValueError(f"wrong backend {key} {name}")
            if int(r["matched"]) + sum(json.loads(r["rejected"]).values()) != int(r["count"]):
                raise ValueError(f"unaccounted seeds {key} {name}")
            if (int(r["gpu_maps"]) != (0 if r["actual"] == "cpu" else int(r["count"])) or
                    int(r["device_maps"]) != (int(r["count"]) if r["actual"] == "device" else 0)):
                raise ValueError(f"fallback {key}")


def previous(m, s):
    # Historical 4,097-input, 256-batch native Windows selection.
    if ((s == "tiny" and m in ("lakes", "mirror")) or
            (s == "standard" and m in ("lakes", "continents", "pangaea", "archipelago", "inland-sea"))):
        return "device"
    if m == "pangaea" and s in ("duel", "tiny"):
        return "ridges"
    if (m in ("continents", "pangaea") or (s == "standard" and m != "highlands")
            or (m == "lakes" and s == "huge")):
        return "terrain"
    return "cpu"


def check_ranges(samples):
    spans = defaultdict(list)
    for sample in samples:
        for key, rows in sample.items():
            r = rows["cpu"]
            start = int(r["first"])
            end = start + int(r["count"])
            if any(start < b and a < end for a, b in spans[key]):
                raise ValueError(f"overlapping seed ranges {key}")
            spans[key].append((start, end))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    root = p.parse_args().folder
    profiles = API["profiles"]()
    names = ["cpu", "terrain", "resident", "device", "auto"]
    runs = combine(*(root / ("matrix-" + part + ".csv") for part in ("all", "resident", "auto", "ridges")))
    check(runs, profiles, names)
    recheck = load(root / "matrix-recheck.csv")
    check(recheck, API["close_profiles"](root / "matrix-all.csv"), ["cpu", "terrain", "device"])
    for s in ("duel", "tiny"):
        if "ridges" not in recheck["pangaea", s] or "ridges" not in runs["pangaea", s]:
            raise ValueError("missing Pangaea ridge measurements")
    extra = [(m, s) for m, s in profiles if s in ("duel", "tiny") and
             m in ("highlands", "tilted-axis", "terra", "mirror", "continents", "wetlands")]
    samples = [runs, recheck]
    for tag in ("4t", "long"):
        sample = load(root / ("matrix-" + tag + ".csv"))
        check(sample, extra, ["cpu", "terrain", "device"])
        samples.append(sample)
    threshold = load(root / "matrix-threshold.csv")
    check(threshold, [("highlands", "duel")], ["cpu", "terrain", "device"])
    samples.append(threshold)
    check_ranges(samples)
    print("Total processed", sum(int(r["count"]) for sample in samples for row in sample.values()
                                 for r in row.values()))
    print("Unique profile/seed pairs", sum(int(row["cpu"]["count"]) for sample in samples
                                            for row in sample.values()))
    print("Old policy estimate (s)", round(sum(float(d[previous(*k)]["seconds"])
                                                for k, d in runs.items()), 2))
    print("New policy estimate (s)", round(sum(float(d[d["auto"]["actual"]]["seconds"])
                                                for d in runs.values()), 2))
    print("Main matrix hits", sum(int(d["cpu"]["matched"]) for d in runs.values()))
    totals = {b: sum(float(d[b]["seconds"]) for d in runs.values()) for b in names}
    rate = {key: {b: float(d[b]["rate"]) for b in names} for key, d in runs.items()}
    print("Inputs per backend", sum(int(d["cpu"]["count"]) for d in runs.values()))
    print("Rechecked profiles", len(recheck))
    print("Seconds", {b: round(v, 2) for b, v in totals.items()})
    print("Auto choices", Counter(d["auto"]["actual"] for d in runs.values()))
    for size in dict.fromkeys(s for m, s in profiles):
        rows = [r for (m, s), r in rate.items() if s == size]
        print(size, len(rows), *(round(median(r[b] for r in rows)) for b in names))
    print("| Map | Size | CPU | Terrain | Resident | Device | Auto choice | Auto |")
    print("|---|---|---:|---:|---:|---:|---|---:|")
    for key in profiles:
        row = [*key, *(round(rate[key][b]) for b in names[:-1]),
               runs[key]["auto"]["actual"], round(rate[key]["auto"])]
        print("|", " | ".join(map(str, row)), "|")


if __name__ == "__main__":
    main()
