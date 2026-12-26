"""Time complete CLI scans. Include device initialization, I/O and ordered hit emission."""
import argparse
import csv
import hashlib
from pathlib import Path
import random
import statistics
import subprocess
import time


def run(binary, case, backend, batch, threads):
    mode, script, size, seed, count = case
    args = [str(binary.resolve()), mode, str(seed), "--count", str(count), "--map", script,
            "--size", size, "--threads", str(threads), "--mode", "secret-societies", "--game-seed", "0"]
    if backend != "release":
        args.extend(["--backend", backend, "--batch-size", str(batch), "--stats"])
    t = time.perf_counter()
    data = subprocess.run(args, capture_output=True, check=True)
    elapsed = time.perf_counter()-t
    n = len(data.stdout.splitlines())-1
    if backend != "release":
        report = dict(x.split("=") for x in data.stderr.decode().strip().split())
        expected = (1 if mode == "scan-games" else count) if backend == "gpu" else 0
        if (int(report["gpu_maps"]) != expected or int(report["matched"]) != n or
                sum(int(v) for k,v in report.items() if k.startswith("rejected_"))+n != count):
            raise ValueError(report)
    if n <= 0:
        raise ValueError("empty test sample")
    return elapsed, n, hashlib.sha256(data.stdout).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("exe", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--release", type=Path)
    p.add_argument("--batches", type=int, nargs="+", default=[256])
    p.add_argument("--rounds", type=int, default=3)
    p.add_argument("--threads", type=int, default=16)
    p.add_argument("--scale", type=int, default=1)
    p.add_argument("--fixed", action="store_true")
    args = p.parse_args()
    rng = random.Random(47)
    with args.output.open("x", newline="") as f:
        out = csv.writer(f)
        out.writerow("mode map size seed count round threads backend batch seconds seeds_per_s hits sha256".split())
        for script, size, count, fixed in [("lakes","tiny",4096,1223), ("continents","standard",2048,100011),
                                           ("pangaea","huge",2048,100001)]:
            case = ("scan-games" if args.fixed else "scan", script, size, fixed if args.fixed else 100000,
                    (count*4 if args.fixed else count)*args.scale)
            methods = [("cpu",256)] + [("gpu",b) for b in args.batches]
            if args.release:
                methods.append(("release",256))
            samples = {m:[] for m in methods}
            expected = None
            for rep in range(args.rounds):
                rng.shuffle(methods)
                for backend, batch in methods:
                    binary = args.release if backend=="release" else args.exe
                    elapsed, hits, digest = run(binary, case, backend, batch, args.threads)
                    if expected is not None and digest != expected:
                        raise ValueError(f"output mismatch {case} {backend} {batch}")
                    expected = digest
                    rate = case[-1]/elapsed
                    samples[backend,batch].append(rate)
                    out.writerow([*case,rep+1,args.threads,backend,batch,elapsed,rate,hits,digest])
                    f.flush()
            print(*case, {str(m):round(statistics.median(a)) for m,a in samples.items()}, flush=True)


if __name__=="__main__":
    main()
