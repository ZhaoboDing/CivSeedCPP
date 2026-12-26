"""Time whole scan processes and compare ordered CSV output and stage counts."""
import argparse
import csv
import hashlib
from pathlib import Path
import random
import subprocess
import time

PROFILES = [
    ("lakes", "tiny", "paititi", 0),
    ("lakes", "standard", "paititi", 0),
    ("continents", "standard", "paititi", 0),
    ("pangaea", "standard", "paititi", 0),
    ("archipelago", "standard", "paititi", 0),
    ("inland-sea", "standard", "paititi", 0),
    ("continents", "standard", "20", 430),
]
BACKENDS = ("cpu", "terrain", "rivers", "candidates", "pipeline")
COUNTERS = ("matched rejected_rivers rejected_wonders river_maps candidate_maps "
            "river_rejected candidate_rejected upload_bytes readback_bytes post_upload post_readback").split()


def scan(args, profile, backend, diagnostics=None):
    script, size, wonder, rivers = profile
    exe = args.cpu if backend == "cpu" else args.gpu
    cmd = [exe.resolve(), "scan", "100000", "--map", script, "--size", size,
           "--count", str(args.count), "--threads", str(args.threads), "--batch-size", str(args.batch),
           "--mode", "secret-societies", "--wonder", wonder, "--min-river-tiles", str(rivers),
           "--backend", backend, "--stats"]
    if script == "mirror":
        cmd += ["--start", "1"]
    start = time.perf_counter()
    result = subprocess.run(cmd, capture_output=True)
    seconds = time.perf_counter() - start
    if result.returncode:
        raise RuntimeError(f"{cmd}: {result.stderr.decode()}")
    stats = {k: int(v) for k, v in (entry.split("=") for entry in result.stderr.decode().split())}
    if diagnostics is not None:
        diagnostics.update(stats)
    if backend == "auto" and stats.get("device_maps") == args.count:
        backend = "device"
    rejected = {k: v for k, v in stats.items() if k.startswith("rejected_")}
    gpu = 0 if backend == "cpu" else args.count
    walked = args.count if backend in ("rivers", "pipeline", "resident", "device") else 0
    survivors = args.count - rejected.get("rejected_rivers", 0)
    tested = survivors if backend in ("candidates", "pipeline", "resident", "device") else 0
    if script == "mirror" and backend == "pipeline":
        tested = 0
    if (stats["matched"] + sum(rejected.values()) != args.count or
            stats["gpu_maps"] != gpu or stats.get("terrain_maps", 0) != gpu or
            stats.get("river_maps", 0) != walked or stats.get("candidate_maps", 0) != tested):
        raise ValueError(f"unexpected counters: {cmd} {stats}")
    row = [*profile, args.count, args.threads, args.batch, backend, seconds, args.count / seconds,
           *(stats.get(k, 0) for k in COUNTERS), hashlib.sha256(result.stdout).hexdigest()]
    if backend in ("resident", "device"):
        if backend == "device" and (stats["post_upload"] or stats["upload_bytes"] != 64*args.count):
            raise ValueError(f"unexpected intermediate upload: {cmd}")
        if (stats["feature_maps"] != survivors or
                stats["placement_maps"] + stats["candidate_rejected"] != survivors or
                stats["placement_rejected"] + stats["candidate_rejected"] != rejected.get("rejected_wonders", 0)):
            raise ValueError(f"unexpected placement counters: {cmd}")
        row.extend(stats[k] for k in ("feature_maps", "placement_maps", "placement_rejected"))
    return row, result.stdout, rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("cpu", "gpu", "output"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--count", type=int, default=4096)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--repeat", type=int, default=1)
    args = parser.parse_args()
    order = random.Random(955)
    with args.output.open("x", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow("map size wonder minimum count threads batch backend seconds rate".split()
                        + COUNTERS + ["sha256", "trial"])
        for trial in range(1, args.repeat + 1):
            for profile in PROFILES:
                backends = list(BACKENDS)
                order.shuffle(backends)
                results = {b: scan(args, profile, b) for b in backends}
                for b in BACKENDS:
                    if results["cpu"][1:] != results[b][1:]:
                        raise ValueError(f"output or rejection mismatch: {profile} {b}")
                    writer.writerow(results[b][0] + [trial])
                stream.flush()
                print(trial, *profile, *(round(results[b][0][9]) for b in BACKENDS), flush=True)


if __name__ == "__main__":
    main()
