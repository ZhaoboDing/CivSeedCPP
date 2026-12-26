"""Compare paired-seed scans and check every CSV byte and the accounting."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import subprocess
import time


def run(exe, backend, prune, first, count, games, minimum):
    cmd = [exe.resolve(), "scan", str(first), "--map", "lakes", "--size", "tiny",
           "--leader", "victoria", "--game-seed", "0", "--games", str(games),
           "--count", str(count), "--threads", "16", "--max-distance", "1",
           "--min-horses", str(minimum), "--backend", backend, "--stats"]
    if not prune:
        cmd.append("--no-prune")
    start = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, check=True)
    elapsed = time.perf_counter() - start
    err = p.stderr.decode()
    stats = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", err)}
    total = count * games
    if ("fallback" in err or stats["pairs"] != total or stats["inputs"] != count or
            stats["matched"] + sum(v for k, v in stats.items() if k.startswith("rejected_")) != total or
            stats["matched"] != len(p.stdout.splitlines()) - 1 or
            stats.get("device_maps", 0) != (0 if backend == "cpu" else count)):
        raise ValueError(err)
    print(backend, prune, count, games, minimum, round(elapsed, 3), round(count/elapsed),
          "maps/s", err.strip(), flush=True)
    return [backend, int(prune), first, count, games, minimum, elapsed, count/elapsed,
            stats["matched"], stats["games_evaluated"], stats.get("pool_rejected", 0),
            stats.get("gpu_region_rejected", 0), stats.get("post_readback", 0),
            hashlib.sha256(p.stdout).hexdigest()], p.stdout


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("cpu", "gpu", "out"):
        p.add_argument(name, type=Path)
    p.add_argument("--long", type=int, default=0, help="additional GPU-only map count")
    args = p.parse_args()
    if args.long and args.long < 4096:
        p.error("--long requires at least 4096 maps to activate auto GPU selection")
    os.environ.pop("CIVSEED_GPU_TIMING", None)
    with args.out.open("x", newline="") as f:
        rows = csv.writer(f)
        rows.writerow("backend prune first maps games horses seconds maps_s hits games_evaluated pool_rejected gpu_region_rejected post_readback sha256".split())
        cases = [(758000, 4097, 32, 5, False), (0, 4097, 32, 2, False),
                 (0, 100000, 128, 5, False), (0, args.long, 128, 5, True)]
        for first, count, games, horses, extra in cases:
            if not count:
                continue
            reference = None
            for backend in ("cpu", "auto"):
                if extra and backend == "cpu":
                    continue
                for prune in ([False, True] if games == 32 else [True]):
                    row, hits = run(args.cpu if backend == "cpu" else args.gpu,
                                    backend, prune, first, count, games, horses)
                    if reference is not None and hits != reference:
                        raise ValueError("CPU/GPU or pruning mismatch")
                    reference = hits
                    rows.writerow(row)
                    f.flush()
            if extra:
                with args.out.with_suffix(".hits.csv").open("xb") as hits:
                    hits.write(reference)


if __name__ == "__main__":
    main()
