"""Cold-start CLI scans. Check every byte and per-stage counts before saving a pair."""
import argparse
import csv
import hashlib
from pathlib import Path
import random
import subprocess
import time

MAPS = ("continents-islands", "seven-seas", "highlands", "archipelago", "inland-sea",
        "fractal", "island-plates", "primordial", "small-continents", "splintered-fractal",
        "terra", "tilted-axis", "wetlands", "shuffle", "mirror")
SIZES = dict(duel=1144, tiny=2280, small=3404, standard=4536, large=5760, huge=6996)


def scan(exe, script, size, count, backend, args):
    n = SIZES[size]
    cmd = [exe, "scan", "100000", "--map", script, "--size", size, "--count", str(count),
           "--mode", "secret-societies", "--backend", backend, "--threads", str(args.threads),
           "--batch-size", str(args.batch), "--min-land", str(n//5), "--min-hills", str(n//25),
           "--min-mountains", str(n//200), "--min-terrain", f"4={n//100}", "--stats"]
    if script == "mirror":
        cmd += ["--start", "1"]
    start = time.perf_counter()
    proc = subprocess.run(cmd, capture_output=True)
    elapsed = time.perf_counter()-start
    if proc.returncode:
        raise RuntimeError(f"{cmd}: {proc.stderr.decode()}")
    stats = {k: int(v) for k, v in (item.split("=") for item in proc.stderr.decode().split())}
    rejected = {k: v for k, v in stats.items() if k.startswith("rejected_")}
    if stats["matched"]+sum(rejected.values()) != count:
        raise ValueError(f"missing results: {cmd}")
    gpu = count if backend == "terrain" else 0
    if stats["gpu_maps"] != gpu or stats.get("terrain_maps", 0) != gpu:
        raise ValueError(f"unexpected backend: {cmd}")
    if gpu and stats["gpu_rejected"] != rejected.get("rejected_base", 0):
        raise ValueError(f"unexpected GPU rejections: {cmd}")
    row = [script, size, count, args.threads, args.batch, backend, elapsed, count/elapsed,
           stats["matched"], rejected.get("rejected_base", 0), stats.get("upload_bytes", 0),
           stats.get("readback_bytes", 0), hashlib.sha256(proc.stdout).hexdigest()]
    return row, (proc.stdout, stats["matched"], rejected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--count", type=int, default=512, help="maps for size coverage")
    parser.add_argument("--long", type=int, default=4096, help="maps for Standard or Mirror Tiny")
    parser.add_argument("--maps", nargs="+", choices=MAPS, default=MAPS)
    parser.add_argument("--cpu-exe", type=Path, help="optional CPU-only binary")
    args = parser.parse_args()
    order = random.Random(852)
    with args.output.open("x", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow("script size count threads batch backend seconds rate matched rejected_base upload readback sha256".split())
        for script in args.maps:
            for size in (["tiny"] if script == "mirror" else SIZES):
                count = args.long if size == "standard" or script == "mirror" else args.count
                if count == 0:
                    continue
                backends = ["cpu", "terrain"]
                order.shuffle(backends)
                results = {}
                for backend in backends:
                    exe = args.cpu_exe if backend == "cpu" and args.cpu_exe else args.exe
                    results[backend] = scan(exe.resolve(), script, size, count, backend, args)
                cpu, gpu = results["cpu"], results["terrain"]
                if cpu[1] != gpu[1]:
                    raise ValueError(f"mismatch: {script} {size} {cpu[0]} {gpu[0]}")
                writer.writerows([cpu[0], gpu[0]])
                stream.flush()
                print(script, size, count, round(cpu[0][7]), round(gpu[0][7]), cpu[0][8:10], flush=True)


if __name__ == "__main__":
    main()
