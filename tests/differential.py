"""Compare the test-only C++ probe with portable.py or the installed XP2 API."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import io
from itertools import islice
import json
from pathlib import Path
import subprocess
import sys


def request(case):
    if case["kind"] == "L":
        return f"L {case['seed']}\n"
    w, h, g, flags, xe, ye, rift = case["spec"]
    ridge = case["ridge"]
    values = (case["seed"], w, h, g, flags, xe, ye, int(rift),
              int(bool(ridge)), *(ridge or (0, 0, 0, 0)))
    return "F " + " ".join(map(str, values)) + "\n"


def cases(args, start, stop):
    from verify import CASES, RIDGES
    from test_portable import VECTORS
    if args.replay:
        yield json.loads(args.replay.read_text())["case"]
        return
    if args.mode == "vectors":
        for params, *_ in VECTORS:
            yield dict(kind="F", seed=params[0], spec=params[1:-1], ridge=params[-1])
        for seed in (2040225286, 12345, -1, 0, -2147483648, 4294967295):
            yield dict(kind="L", seed=seed)
        return
    for i in range(start, stop):
        seed = i * 2654435761 & 0xffffffff
        if args.mode == "edges":
            # Each block of 64 cycles all exponent pairs. Across eight blocks
            # exercise every flag mask, coarse/fine extremes and narrow maps.
            xe, ye = i % 8, (i // 8) % 8
            flags = (i + 13 * (i // 64)) % 64
            grain = (-3, 0, 1, 2, 4, 6, 7, 12)[(i // 64) % 8]
            spec = (1 + i % 71, 1 + i % 43, grain, flags, xe, ye, xe >= 5 and i % 3 == 0)
            yield dict(kind="F", index=i, seed=seed, spec=spec, ridge=None)
        elif args.mode == "lakes":
            yield dict(kind="L", index=i, seed=seed)
        else:
            pos = i % len(CASES)
            yield dict(kind="F", index=i, seed=seed, spec=CASES[pos],
                       ridge=RIDGES[pos] if args.mode == "ridges" else None)


def stages(case, gc):
    from portable import Random, Fractal
    rng = gc.new_random(case["seed"]) if gc else Random(case["seed"])

    def create(w, h, g, flags, xe, ye, rf=None):
        if gc:
            return gc.new_fractal().init(w, h, g, rng, flags, rf, xe, ye)
        return Fractal(rng, w, h, g, flags, rf, xe, ye)

    if case["kind"] == "L":
        fields = []
        for i, (g, xe, ye) in enumerate([(3, 6, 5), (4, 7, 6), (5, 7, 6), (3, 7, 6), (3, 7, 6)]):
            fields.append(create(60, 38, g, 1, xe, ye))
            yield f"field{i+1}", fields[-1], rng
        for i in (3, 4):
            fields[i].build_ridges(rng, 13, 1, 10, 5)
            yield f"ridges{i+1}", fields[i], rng
    else:
        w, h, g, flags, xe, ye, rift = case["spec"]
        rf = None
        if rift:
            rf = create(w, h, 1, 0, xe, ye)
            yield "rift", rf, rng
        field = create(w, h, g, flags, xe, ye, rf)
        yield "base", field, rng
        if case["ridge"]:
            field.build_ridges(rng, *case["ridge"])
            yield "ridges", field, rng


def compare(pipe, f, rng, native):
    def pack(grid):
        if native:
            if grid.min() < 0 or grid.max() > 255:
                raise ValueError("native grid outside byte range")
            return grid.astype("uint8").tobytes()
        return b"".join(map(bytes, grid))

    grid = f.frac() if native else f.data
    plots = f.height_map()
    nx, ny = len(grid)-1, len(grid[0])-1
    w, h = len(plots[0]), len(plots)
    expected = [nx, ny, w, h, rng.calls, rng.seed]
    actual = list(map(int, pipe.readline().split()))
    if len(actual) != len(expected):
        return dict(item="header", expected=expected, cpp=actual)
    for key, a, b in zip(("nx", "ny", "width", "height", "calls", "state"), expected, actual):
        if a != b:
            return dict(item=key, expected=int(a), cpp=b)
    for name, a, stride in (("grid", pack(grid), ny+1), ("plots", pack(plots), w),
                            ("percentiles", bytes(f.height_from_percent(p) for p in range(101)), 1)):
        b = pipe.read(len(a))
        if len(b) != len(a):
            return dict(item=name+" length", expected=len(a), cpp=len(b))
        if a != b:
            i = next(i for i in range(len(a)) if a[i] != b[i])
            result = dict(item=name, expected=a[i], cpp=b[i])
            if name == "percentiles":
                result["pct"] = i
            else:
                x, y = divmod(i, stride)
                result["x"], result["y"] = (x, y) if name == "grid" else (y, x)
            return result
    return None


def worker(args, start, stop):
    sys.path.insert(0, str(args.reference / "research/fractal"))
    gc = None
    if args.backend == "native":
        sys.path.insert(0, str(args.reference / "seedscout/native"))
        from gamecore_host import GameCore
        gc = GameCore()
    items = cases(args, start, stop)
    size = n = plots = 0
    while batch := list(islice(items, 64)):
        size += len(batch)
        payload = "".join(map(request, batch)).encode()
        run = subprocess.run([args.probe], input=payload, capture_output=True)
        pipe = io.BytesIO(run.stdout)
        for case in batch:
            for stage, field, rng in stages(case, gc):
                diff = compare(pipe, field, rng, gc is not None)
                if diff:
                    if run.stderr:
                        diff["stderr"] = run.stderr.decode(errors="replace")
                    return (dict(case=case, stage=stage, backend=args.backend, **diff), 0, 0, 0)
                n += 1
                plots += 60*38 if case["kind"] == "L" else case["spec"][0]*case["spec"][1]
        run.check_returncode()
        if pipe.read(1):
            raise RuntimeError("trailing probe data")
    return None, size, n, plots


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, default=root.parent / "civ6-seed-scout")
    parser.add_argument("--probe", type=Path, default=root / "build/tests/seed_probe.exe")
    parser.add_argument("--backend", choices=["portable", "native"], default="portable")
    parser.add_argument("--mode", choices=["vectors", "base", "ridges", "lakes", "edges"], default="vectors")
    parser.add_argument("--count", type=int, default=20)
    parser.add_argument("--workers", type=int, default=1)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    if args.replay:
        args.backend = json.loads(args.replay.read_text())["backend"]
    if args.mode == "edges" and args.backend != "portable":
        parser.error("edge cases are only for the portable reference")
    if args.mode == "vectors" or args.replay:
        args.workers = 1
    if not 1 <= args.workers <= min(32, args.count) or args.count > 2**32:
        parser.error("require 1 <= workers <= min(count, 32), count <= 2**32")
    bounds = [args.count*i//args.workers for i in range(args.workers+1)]
    total = checks = plots = 0
    with ProcessPoolExecutor(args.workers) as pool:
        for failure, size, n, cells in pool.map(worker, [args]*args.workers, bounds, bounds[1:]):
            if failure:
                path = Path(f"failure-{args.backend}-{args.mode}-{failure['case']['seed']}.json")
                path.write_text(json.dumps(failure, indent=2))
                print(failure, file=sys.stderr)
                print(f'Replay: & "{sys.executable}" -B "{__file__}" --probe "{args.probe}" '
                      f'--reference "{args.reference}" --replay "{path}"', file=sys.stderr)
                return 1
            total += size
            checks += n
            plots += cells
    mode = "replay" if args.replay else args.mode
    print(f"PASS C++ vs {args.backend} {mode}: {total} cases, {checks} stages, "
          f"{plots} plots, {checks*101} percentile queries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
