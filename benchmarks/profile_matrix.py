"""Time real CLI scans, retaining a CPU oracle and all rejection counters per profile."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import random
import re
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
FIELDS = ("map size first count threads batch requested actual seconds rate matched "
          "rejected gpu_maps device_maps upload readback sha256").split()


def profiles():
    text = (ROOT / "include/civseed/profile.hpp").read_text(encoding="utf-8")
    names = re.findall(r'^    \{"([a-z-]+)","[^"]+\.lua"', text, re.M)
    sizes = re.findall(r'^    \{"([a-z]+)","[A-Z]+",\d+,\d+,', text, re.M)
    pairs = [(m, s) for m in names for s in sizes if m != "mirror" or s == "tiny"]
    if len(set(pairs)) != 103 or len(pairs) != 103:
        raise ValueError("check profile list")
    return pairs


def run(args, m, s, backend):
    exe = args.cpu if backend == "cpu" else args.gpu
    cmd = [exe.resolve(), "scan", str(args.first), "--count", str(args.count), "--threads",
           str(args.threads), "--batch-size", str(args.batch), "--map", m, "--size", s,
           "--backend", backend, "--mode", "secret-societies", "--wonder", "paititi", "--stats"]
    if m == "mirror":
        cmd += ["--start", "1"]
    clock = time.perf_counter()
    proc = subprocess.run(cmd, capture_output=True, timeout=180)
    seconds = time.perf_counter() - clock
    err = proc.stderr.decode(errors="replace")
    if proc.returncode or "fallback" in err:
        raise RuntimeError(err)
    stats = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", err)}
    rejected = {k: v for k, v in stats.items() if k.startswith("rejected_")}
    gpu, device = stats["gpu_maps"], stats.get("device_maps", 0)
    actual = ("device" if device else "resident" if stats.get("placement_maps") else "terrain" if stats.get("terrain_maps")
              else "ridges" if gpu else "cpu")
    if backend != "auto" and actual != backend:
        raise ValueError((backend, stats))
    if (stats["inputs"] != args.count or stats["matched"] + sum(rejected.values()) != args.count
            or len(proc.stdout.splitlines()) != stats["matched"] + 1
            or gpu != (0 if actual == "cpu" else args.count)):
        raise ValueError(stats)
    if device and (device != args.count or stats["post_upload"] or stats["upload_bytes"] != 64*args.count
                   or stats["river_maps"] != device or stats["candidate_maps"] != device
                   or stats["placement_rejected"] + stats["candidate_rejected"] != rejected.get("rejected_wonders", 0)):
        raise ValueError(stats)
    return [m, s, args.first, args.count, args.threads, args.batch, backend, actual,
            seconds, args.count/seconds, stats["matched"], json.dumps(rejected, sort_keys=True),
            gpu, device, stats.get("upload_bytes", 0) + stats.get("post_upload", 0),
            stats.get("readback_bytes", 0) + stats.get("post_readback", 0),
            hashlib.sha256(proc.stdout).hexdigest()], proc.stdout


def close_profiles(path):
    # Longer runs amortize startup costs. Retest every profile where the full
    # device backend did not clear both alternatives by at least 10%.
    rates = {}
    with path.open(newline="") as stream:
        for r in csv.DictReader(stream):
            rates.setdefault((r["map"], r["size"]), {})[r["actual"]] = float(r["rate"])
    # Include both former ridge-only defaults even if the margin is larger.
    return {p for p, d in rates.items() if d["device"] < 1.10 * max(d["cpu"], d["terrain"])
            or (p[0] == "pangaea" and p[1] in ("duel", "tiny"))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cpu", "gpu", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--first", type=int, default=610000)
    parser.add_argument("--count", type=int, default=4097)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--backends", nargs="+", default=["cpu", "device", "terrain"])
    parser.add_argument("--reference", type=Path, help="CPU records from an identical scan")
    parser.add_argument("--recheck", type=Path, help="retest close profiles from a previous matrix")
    parser.add_argument("--maps", nargs="+", help="only specified map names")
    parser.add_argument("--sizes", nargs="+")
    args = parser.parse_args()
    os.environ.pop("CIVSEED_GPU_TIMING", None)
    pairs = profiles()
    rng = random.Random(751)
    rng.shuffle(pairs)
    oracle = {}
    if args.reference:
        with args.reference.open(newline="") as source:
            for r in csv.DictReader(source):
                if r["requested"] == "cpu":
                    if tuple(int(r[k]) for k in FIELDS[2:6]) != (args.first, args.count, args.threads, args.batch):
                        raise ValueError("different CPU input")
                    oracle[r["map"], r["size"]] = r
    selected = close_profiles(args.recheck) if args.recheck else set(pairs)
    failures = []
    with args.output.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(FIELDS)
        for idx, (m, s) in enumerate(pairs, 1):
            if (m, s) not in selected:
                continue
            if (args.maps and m not in args.maps) or (args.sizes and s not in args.sizes):
                continue
            records = []
            order = args.backends.copy()
            if args.recheck and m == "pangaea" and s in ("duel", "tiny") and "ridges" not in order:
                order.append("ridges")
            rng.shuffle(order)
            for b in order:
                try:
                    row, data = run(args, m, s, b)
                    records.append((row, data))
                    writer.writerow(row)
                    f.flush()
                except Exception as exc:
                    failures.append((m, s, b, str(exc)))
                    print("ERROR", *failures[-1], flush=True)
            if not records:
                continue
            ref, data = records[0]
            for row, hits in records:
                if hits != data or row[10:12] != ref[10:12]:
                    failures.append((m, s, row[6], "output mismatch"))
                    print("ERROR", *failures[-1], flush=True)
            if args.reference:
                cpu = oracle[m, s]
                if cpu["sha256"] != ref[-1] or cpu["rejected"] != ref[11] or int(cpu["matched"]) != ref[10]:
                    failures.append((m, s, "CPU mismatch"))
                    print("ERROR", *failures[-1], flush=True)
            if idx % 10 == 0 or idx == len(pairs):
                print(idx, m, s, [(r[7], round(r[9])) for r, _ in records], flush=True)
    if failures:
        raise RuntimeError(failures)
    print("All selected outputs and rejection counters agree.")


if __name__ == "__main__":
    main()
