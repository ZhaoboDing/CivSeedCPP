"""Time the unmodified release CLI, including process startup and ordered CSV output."""
import argparse
import csv
import hashlib
from pathlib import Path
import random
import statistics
import subprocess
import time

# Each fixed map has Paititi. Use no distance/resource filters so a skipped map is visible.
CASES = [
    ("scan", "lakes", "tiny", 100000, 1024),
    ("scan", "continents", "standard", 100000, 768),
    ("scan", "pangaea", "huge", 100000, 512),
    ("scan-games", "lakes", "tiny", 1223, 4096),
    ("scan-games", "continents", "standard", 100011, 3072),
    ("scan-games", "pangaea", "huge", 100001, 2048),
]


def run(exe, case, threads, count):
    mode, script, size, seed, _ = case
    cmd = [exe, mode, str(seed), "--map", script, "--size", size, "--mode", "secret-societies",
           "--game-seed", "0", "--count", str(count), "--threads", str(threads)]
    start = time.perf_counter_ns()
    data = subprocess.check_output(cmd)
    elapsed = (time.perf_counter_ns() - start) / 1e9
    rows = data.splitlines()
    if not rows or not rows[0].startswith(b"map_seed,game_seed,leader,"):
        raise RuntimeError("missing CSV header")
    if mode == "scan-games" and len(rows) < 2:
        raise RuntimeError("no games evaluated on the fixed map")
    return elapsed, len(rows)-1, hashlib.sha256(data).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("exe", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--threads", nargs="+", type=int, default=[1,2,4,6,8,10,12,14,16,20,24])
    p.add_argument("--repeat", type=int, default=3)
    args = p.parse_args()
    if args.repeat < 1 or len(set(args.threads)) != len(args.threads) or 1 not in args.threads:
        p.error("use at least one round and unique thread counts including 1")
    exe = args.exe.resolve()
    print("SHA256", hashlib.sha256(exe.read_bytes()).hexdigest(), flush=True)
    rng = random.Random(730)
    with args.output.open("x", newline="", encoding="utf-8") as out:
        writer = csv.writer(out)
        writer.writerow("mode map size seed count round threads seconds seeds_per_s hits csv_sha256".split())
        for case in CASES:
            count = case[-1]
            run(exe, case, min(8,max(args.threads)), 64)
            samples = {n:[] for n in args.threads}
            expected = None
            for trial in range(1, args.repeat+1):
                order = args.threads.copy()
                rng.shuffle(order)
                for n in order:
                    seconds, hits, digest = run(exe, case, n, count)
                    if expected is not None and digest != expected:
                        raise RuntimeError(f"non-deterministic output for {case} with {n} threads")
                    expected = digest
                    samples[n].append(count/seconds)
                    writer.writerow([*case,trial,n,seconds,count/seconds,hits,digest])
                    out.flush()
            print(*case, "hits",hits,"seeds/s",
                  {n:round(statistics.median(v),1) for n,v in samples.items()}, flush=True)


if __name__ == "__main__":
    main()
