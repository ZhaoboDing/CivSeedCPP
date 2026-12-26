"""Time the same CPU searches on two CivSeedCPP builds and Civ6SeedLab-CPP v0.4.0."""
import argparse
import csv
import hashlib
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


def scan(exe, lab, script, task, path):
    fixed = task == "fixed"
    seed = "345002" if fixed else "344960"
    shared = ["--map", script, "--threads", "16", "--temperature", "2", "--rainfall", "2",
              "--resources", "3", "--start", "3"]
    if lab:
        args = ["scan", "--first", seed, "--count", "1" if fixed else "4096",
                "--size", "3", "--game", "1", "--age", "1", "--sea", "2", "--ley", "1",
                "--leader", "LEADER_VICTORIA_ALT", "--ai", "7", "--minors", "12", "--csv", path]
        if task != "starts":
            args += ["--wonder", "45", "--around", "wonder", "--radius", "1",
                     "--horses", "3", "--max-distance", "1"]
        if fixed or task == "paired":
            args += ["--games", "4096" if fixed else "32", "--keep", "all"]
    else:
        args = ["scan-games" if fixed else "scan", seed, "--count", "4096", "--backend", "cpu",
                "--size", "standard", "--game-seed", "1", "--world-age", "1", "--sea-level", "2",
                "--mode", "secret-societies", "--leader", "victoria", "--players", "8",
                "--city-states", "12", "--stats", "--out", path]
        args += ["--wonder", "none"] if task == "starts" else ["--max-distance", "1", "--min-horses", "3"]
        if task == "paired":
            args += ["--games", "32"]
    start = time.perf_counter()
    subprocess.run([exe, *args, *shared], check=True, capture_output=True)
    elapsed = time.perf_counter() - start
    with path.open(encoding="utf-8-sig", newline="") as f:
        keys = ["地图种子", "游戏种子", "出生X", "出生Y"] if lab else ["map_seed", "game_seed", "x", "y"]
        if task != "starts":
            keys += ["距主奇观", "马数"] if lab else ["distance", "horses"]
        rows = [tuple(r[k] for k in keys) for r in csv.DictReader(f)]
    return elapsed, rows, hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ("baseline", "optimized", "seedlab", "output"):
        p.add_argument(arg, type=Path)
    p.add_argument("--rounds", type=int, default=5)
    args = p.parse_args()
    if args.rounds < 1:
        p.error("expected at least one round")
    builds = ["baseline", "optimized", "seedlab"]
    with args.output.open("x", newline="") as out, tempfile.TemporaryDirectory(dir=args.output.parent) as d:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow("map task round build seconds rows csv_sha256".split())
        for script, task in [("lakes", "starts"), ("lakes", "single"), ("lakes", "paired"),
                             ("lakes", "fixed"), ("continents", "single"), ("continents", "paired")]:
            times = {b: [] for b in builds}
            hashes, results = {}, {}
            for i in range(args.rounds):
                offset = i % len(builds)
                for b in builds[offset:] + builds[:offset]:
                    path = Path(d) / f"{script}-{task}-{b}-{i}.csv"
                    sec, rows, digest = scan(getattr(args, b).resolve(), b == "seedlab", script, task, path)
                    if hashes.setdefault(b, digest) != digest:
                        raise ValueError(f"unstable output on {script} {task} {b}")
                    times[b].append(sec)
                    results[b] = rows
                    writer.writerow([script, task, i+1, b, f"{sec:.6f}", len(rows), digest])
                    out.flush()
                if hashes["baseline"] != hashes["optimized"]:
                    raise ValueError(f"CivSeedCPP output changed on {script} {task}")
            a, b = results["baseline"], results["seedlab"]
            differences = len(set(a).symmetric_difference(b)) // 2 if len(a) == len(b) else "different counts"
            if (task != "starts" and sorted(a) != sorted(b)) or (task == "starts" and len(a) != 4096):
                raise ValueError(f"check results on {script} {task}")
            print(script, task, {k: round(statistics.median(v), 4) for k, v in times.items()},
                  "rows", len(a), "different vs SeedLab", differences, flush=True)


if __name__ == "__main__":
    main()
