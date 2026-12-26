"""Matched search benchmarks against unmodified civ6-seed-scout. See SCOUT.md."""
import argparse
import concurrent.futures
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time

# name -> script, size, first map, number of maps, games per map (from 1)
CASES = {
    "standard": ("Lakes", "standard", 344960, 64, 1),
    "tiny": ("Lakes", "tiny", 760192, 64, 1),
    "continents": ("Continents", "standard", 344960, 64, 1),
    "fixed": ("Lakes", "standard", 345002, 1, 64),
    "paired": ("Lakes", "standard", 344996, 8, 8),
}
OPTIONS = dict(world_age=1, temperature=2, rainfall=2, sea_level=2, resources=3, start=3)
LEADER = "LEADER_VICTORIA_ALT"
FIELDS = ("terrain feature resource resource_count improvement area continent river_w river_nw river_ne "
          "river_w_flow river_nw_flow river_ne_flow cliff_w cliff_nw cliff_ne coastal_lowland").split()


def require(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def pairs(case):
    script, size, first, count, games = CASES[case]
    return [(m, g) for m in range(first, first + count) for g in range(1, games + 1)]


def digest(columns, starts):
    import numpy as np
    h = hashlib.sha256()
    for k in FIELDS:
        h.update(np.asarray(columns[k], dtype="<i4").tobytes())
    h.update(np.asarray(sorted(starts), dtype="<i4").tobytes())
    return h.hexdigest()


def worker():
    # Session uses a process-local VM. As in roll.py, use one child per pair.
    sys.path.insert(0, sys.argv[2])
    import session
    script, size, m, g, players = json.load(sys.stdin)
    s = session.Session("XP2:" + script + ".lua", "MAPSIZE_" + size.upper(), m, g,
                        players=players, city_state_defaults="hid", post_mods="auto", map_cfg=OPTIONS)
    result = s.run()
    require(not result.get("error") and s.call_path == "c", (m, g, result.get("error"), s.call_path))
    print("GRID", digest({k: getattr(s.world, k) for k in FIELDS}, s.setup.start_plot.items()))


def scout(root, case, threads):
    import resolve_players as rp
    import leader_values
    db = rp.default_gameplay_db()
    data = rp.Data(db)
    lv, _ = leader_values.auto(db)
    script, size = CASES[case][:2]
    n = 4 if size == "tiny" else 8

    def run(pair):
        m, g = pair
        majors = [{"leader": LEADER, "human": True}] + [{"leader": None} for _ in range(n - 1)]
        resolved = rp.resolve(g, majors, n * 3 // 2, data, lv)
        players = {k: resolved[k] for k in ("majors", "minors", "ids", "barbarians")}
        p = subprocess.run([sys.executable, str(Path(__file__).resolve()), "_worker", str(root)],
                           cwd=root, capture_output=True, check=False, timeout=180,
                           input=json.dumps([script, size, m, g, players]).encode())
        require(p.returncode == 0 and b"GRID " in p.stdout, (m, g, p.stderr[-1000:]))
        return p.stdout.rsplit(b"GRID ", 1)[1].splitlines()[0].decode()

    with concurrent.futures.ThreadPoolExecutor(max_workers=threads) as pool:
        return list(pool.map(run, pairs(case)))


def record(path, fields, values):
    new = not path.exists()
    with path.open("a", encoding="utf-8", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        if new:
            writer.writerow(fields.split())
        writer.writerow(values)
    print(*values[:8], flush=True)


def run_scout(args):
    root = (args.scout / "seedscout/mapgen").resolve()
    sys.path[:0] = [str(root), str(root / "setup")]
    os.environ.update(OPENBLAS_NUM_THREADS="1", OMP_NUM_THREADS="1", MKL_NUM_THREADS="1")
    for i in range(args.repeats):
        names = list(CASES)
        for name in names[i:] + names[:i]:
            begin = time.perf_counter()
            hashes = scout(root, name, args.threads)
            dt = time.perf_counter() - begin
            record(args.out / "scout.csv", "case round threads pairs seconds grid_sha256",
                   [name, i + 1, args.threads, len(hashes), f"{dt:.6f}", aggregate(hashes)])


def aggregate(hashes):
    return hashlib.sha256("".join(hashes).encode()).hexdigest()


if __name__ == "__main__" and sys.argv[1:2] == ["_worker"]:
    worker()
    sys.exit()


BULK = {("standard", t) for t in ("all", "hills", "paititi", "rare")} | {
    ("tiny", "rare"), ("paired", "rare"), ("fixed", "rare")}

# A single full-generation baseline supplies the answers to every predicate
# for a given case. Scout timing excludes even our final predicate reduction.
TASKS = {
    "standard": ["all", "hills", "start", "paititi", "adjacent", "rare"],
    "tiny": ["all", "rare"],
    "continents": ["all", "paititi"],
    "fixed": ["rare"],
    "paired": ["rare"],
}
FILTERS = {"all": "--wonder none", "hills": "--wonder none --min-hills 750",
           "start": "--wonder none --region start:3:resource:42=2",
           "paititi": "", "adjacent": "--max-distance 1", "rare": "--max-distance 1 --min-horses 3"}


def flags(case):
    script, size = CASES[case][:2]
    return ["--leader", "victoria", "--map", script.lower(), "--size", size,
            "--mode", "secret-societies", *[x for k, v in OPTIONS.items()
                                           for x in ("--" + k.replace("_", "-"), str(v))]]


def expected(d):
    w = d["width"]
    start = dict(d["starts"])[0]
    wonder = [i for i, f in enumerate(d["feature"]) if f == 45]

    def distance(a, b):
        y, x = divmod(a, w)
        r, c = divmod(b, w)
        q = x - y // 2 - c + r // 2
        return min(max(abs(dx), abs(y - r), abs(dx + y - r)) for dx in (q - w, q, q + w))

    def near(i):
        return min((distance(i, j) for j in wonder), default=-1)

    strategic = [(i, k) for i, k in enumerate(d["resource"]) if k in (42, 43)]
    ring = [k for i, k in strategic if near(i) == 1]
    h, iron = ring.count(42), ring.count(43)
    dist = near(start)
    result = {}
    if sum(k == 42 and 1 <= distance(start, i) <= 3 for i, k in strategic) >= 2:
        result["start"] = (-1, 0, 0)
    result["all"] = (-1, 0, 0)
    if wonder:
        result["paititi"] = (dist, h, iron)
        if dist == 1:
            result["adjacent"] = (dist, h, iron)
            if h >= 3 and h + iron >= 5:
                result["rare"] = (dist, h, iron)
    return {name: (d["map_seed"], d["game_seed"], start, *counts) for name, counts in result.items()}


def read_rows(path):
    with path.open(encoding="utf-8") as src:
        return list(csv.DictReader(src))


def check_difference(args, name, refs, hashes, rows):
    # Keep this mismatch visible and fail closed on any extra differing seed.
    import numpy as np
    require(name == "continents" and args.reference,
            f"{name}: grid mismatch. For Continents provide --reference with the roll.py output")
    source = args.reference / (name + "1")
    grids = {}
    for line in (source / "results.jsonl").read_bytes().splitlines():
        row = json.loads(line)
        folder = Path(row["dir"])
        pl = json.loads((folder / "map.scoutmap.json").read_bytes())["players"]
        with np.load(folder / "grid.npz") as grid:
            key = row["map_seed"], row["game_seed"]
            grids[key] = digest(grid, [(p["player"], p["plot"]) for p in pl if p["plot"] >= 0])
            if key == (344965, 1):
                require(45 not in grid["feature"] and pl[0]["plot"] == 3375, key)
    order = pairs(name)
    require(all(r["grid_sha256"] == aggregate([grids[k] for k in order]) for r in refs), name)
    diff = [k for k, h in zip(order, hashes) if grids[k] != h]
    require(diff == [(344965, 1)], diff)
    row = rows[order.index(diff[0])]
    require(row["all"][2] == 3515 and "paititi" not in row, row)
    print("WARNING: Continents 344965 / 1, Scout start 3375, C++ 3515. Throughput only.", flush=True)


def verify(args):
    baseline = read_rows(args.out / "scout.csv")
    truth = {}
    for name in CASES:
        rows, hashes = [], []
        for m, g in pairs(name):
            cmd = [args.cpp, "generate", str(m), "--game-seed", str(g), "--detail", "mapdump", *flags(name)]
            d = json.loads(subprocess.check_output(cmd))
            hashes.append(digest(d, d["starts"]))
            rows.append(expected(d))
        refs = [r for r in baseline if r["case"] == name]
        require(refs, name)
        if any(r["grid_sha256"] != aggregate(hashes) for r in refs):
            check_difference(args, name, refs, hashes, rows)
        record(args.out / "grids.csv", "case pairs grid_sha256", [name, len(rows), aggregate(hashes)])
        truth[name] = {f: [v[f] for v in rows if f in v] for f in TASKS[name] if f != "hills"}
        print(name, {f: len(v) for f, v in truth[name].items()}, flush=True)
    return truth


def scan(args, case, task, backend, large):
    _, _, first, maps, games = CASES[case]
    if large:
        if case == "fixed":
            games = large
        else:
            maps = large
            if case == "paired":
                games = 32
    fixed = case == "fixed"
    cmd = [args.cpp, "scan-games" if fixed else "scan", str(first), "--game-seed", "1",
           "--count", str(games if fixed else maps), "--threads", str(args.threads),
           "--backend", backend, "--stats", *flags(case), *FILTERS[task].split()]
    if not fixed:
        cmd += ["--games", str(games)]
    start = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, check=True)
    err = p.stderr.decode()
    stats = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", err)}
    hits = []
    for row in csv.DictReader(p.stdout.decode().splitlines()):
        m, g, s, d, h, i = (int(row[k]) for k in ("map_seed", "game_seed", "start", "distance", "horses", "iron"))
        if task != "rare" or (d == 1 and h + i >= 5):
            hits.append((m, g, s, d, h, i))
    dt = time.perf_counter() - start
    require("fallback" not in err and stats.get("pairs", stats["inputs"]) == maps * games and
            stats["matched"] + sum(v for k, v in stats.items() if k.startswith("rejected_")) == maps * games, err)
    if large >= 4096 and backend == "auto" and not fixed:
        require(stats["gpu_maps"] == maps, err)
    return hits, [maps, games, f"{dt:.6f}", len(hits), stats["gpu_maps"], stats.get("games_evaluated", ""),
                  stats["matched"], hashlib.sha256(json.dumps(hits).encode()).hexdigest()]


def run_cpp(args):
    target = args.out / ("bulk.csv" if args.large else "matched.csv")
    require(not target.exists(), target)
    if not args.large:
        require(not (args.out / "grids.csv").exists(), "use a fresh output directory")
    truth = {} if args.large else verify(args)
    for i in range(args.repeats):
        for case, tasks in TASKS.items():
            for task in tasks:
                # Hills are tested before volcano placement. Scout only exports the final grid.
                if not args.large and task == "hills":
                    continue
                if args.large and (case, task) not in BULK:
                    continue
                engines = ["cpu", "auto"] if args.large else ["auto"]
                shift = i % len(engines)
                for engine in engines[shift:] + engines[:shift]:
                    hits, metrics = scan(args, case, task, engine, args.large)
                    ref = truth.setdefault(case, {}).setdefault(task, hits)
                    require(ref == hits, (case, task, engine, len(ref), len(hits), ref[:2], hits[:2]))
                    record(target, "case task backend round threads maps games seconds hits gpu_maps "
                           "games_evaluated candidates hit_sha256", [case, task, engine, i + 1, args.threads, *metrics])



def roll(args):
    import numpy as np
    target = args.out / "roll.csv"
    require(not target.exists(), target)
    for case, (script, size, first, count, games) in CASES.items():
        path = (args.roll / (case + "1")).resolve()
        if args.scout:
            require(not path.exists(), path)
            n = 4 if size == "tiny" else 8
            cmd = [sys.executable, "-B", args.scout / "seedscout/mapgen/roll.py",
                   "--script", "XP2:" + script + ".lua", "--size", size, "--human", LEADER,
                   "--majors", str(n), "--city-states", str(3 * n // 2),
                   "--map-seeds", f"{first}..{first+count-1}", "--game-seeds", f"1..{games}",
                   "--workers", str(args.threads), "--map-options",
                   ",".join(f"{k}={v}" for k, v in OPTIONS.items()), "--filter", "none", "--no-snapshot",
                   "--out", path]
            start = time.perf_counter()
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
            (path / "wall.txt").write_text(str(time.perf_counter() - start))
        hashes = {}
        for line in (path / "results.jsonl").read_bytes().splitlines():
            row = json.loads(line)
            require(row["call_path"] == "c" and row["status"] == "pass", case)
            folder = Path(row["dir"])
            pl = json.loads((folder / "map.scoutmap.json").read_bytes())["players"]
            with np.load(folder / "grid.npz") as grid:
                hashes[row["map_seed"], row["game_seed"]] = digest(
                    grid, [(p["player"], p["plot"]) for p in pl if p["plot"] >= 0])
        require(set(hashes) == set(pairs(case)), case)
        value = aggregate([hashes[k] for k in pairs(case)])
        refs = [r for r in read_rows(args.out / "scout.csv") if r["case"] == case]
        require(refs and all(r["grid_sha256"] == value for r in refs), (case, value))
        record(target, "case threads pairs seconds grid_sha256",
               [case, args.threads, len(hashes), (path / "wall.txt").read_text().strip(), value])


def summary(out):
    base = read_rows(out / "scout.csv") if (out / "scout.csv").exists() else []
    if (out / "latency.csv").exists():
        samples = read_rows(out / "latency.csv")
        for name in ("single", "prefix"):
            rows = [r for r in samples if r["case"] == name]
            scout_s = statistics.median(float(r["scout_seconds"]) for r in rows)
            cpp_s = statistics.median(float(r["cpp_seconds"]) for r in rows)
            print(name, f"Scout {scout_s:.6f}s C++ {cpp_s:.6f}s {scout_s / cpp_s:.1f}x")
    for file in ["matched.csv", "bulk.csv"]:
        if not (out / file).exists():
            continue
        results = read_rows(out / file)
        for case, task, backend in dict.fromkeys((r["case"], r["task"], r["backend"]) for r in results):
            rows = [r for r in results if (r["case"], r["task"], r["backend"]) == (case, task, backend)]
            r = rows[0]
            times = [float(v["seconds"]) for v in rows]
            dt = statistics.median(times)
            if file == "matched.csv":
                ref = statistics.median(float(v["seconds"]) for v in base if v["case"] == case)
                ratio = f"{ref / dt:.1f}x vs Scout"
            elif backend == "auto" and int(r["gpu_maps"]):
                ref = statistics.median(float(v["seconds"]) for v in results
                                        if (v["case"], v["task"], v["backend"]) == (case, task, "cpu"))
                ratio = f"{ref / dt:.2f}x vs CPU"
            else:
                ratio = "-"
            unit = "games" if case == "fixed" else "maps"
            print(case, task, backend, f"{dt:.6f}s {int(r[unit]) / dt:.1f} {unit}/s", ratio,
                  "hits", r["hits"], "GPU", r["gpu_maps"], "inner", r["games_evaluated"],
                  f"range {min(times):.4f}..{max(times):.4f}")



def latency(args):
    """Measure one full map and a fixed prefix ending at the known first hit."""
    root = (args.scout / "seedscout/mapgen").resolve()
    sys.path[:0] = [str(root), str(root / "setup")]
    os.environ.update(OPENBLAS_NUM_THREADS="1", OMP_NUM_THREADS="1", MKL_NUM_THREADS="1")
    CASES.update(single=("Lakes", "standard", 345002, 1, 1),
                 prefix=("Lakes", "standard", 344960, 43, 1))
    path = args.out / "latency.csv"
    require(not path.exists(), path)
    hashes = []
    for m, g in pairs("prefix"):
        cmd = [args.cpp, "generate", str(m), "--game-seed", str(g), "--detail", "mapdump", *flags("prefix")]
        d = json.loads(subprocess.check_output(cmd))
        require(("rare" in expected(d)) == (m == 345002), m)
        hashes.append(digest(d, d["starts"]))
    single_cmd = [args.cpp, "generate", "345002", "--game-seed", "1",
                  "--detail", "mapdump", *flags("single")]
    for name in ("single", "prefix"):
        ref = hashes[-1:] if name == "single" else hashes
        for i in range(args.repeats):
            start = time.perf_counter()
            result = scout(root, name, args.threads)
            seconds = time.perf_counter() - start
            require(result == ref, name)
            if name == "single":
                start = time.perf_counter()
                payload = subprocess.check_output(single_cmd)
                cpp = time.perf_counter() - start
                d = json.loads(payload)
                require(digest(d, d["starts"]) == ref[0], name)
            else:
                hits, metrics = scan(args, name, "rare", "auto", 0)
                cpp = float(metrics[2])
                require(hits == [(345002, 1, 2962, 1, 4, 1)], hits)
            record(path, "case round pairs scout_seconds cpp_seconds grid_sha256",
                   [name, i + 1, len(ref), f"{seconds:.6f}", f"{cpp:.6f}", aggregate(ref)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--scout", type=Path, help="upstream repository with compiled _mgfast")
    parser.add_argument("--roll", type=Path, help="with --scout, run unmodified roll.py into a fresh directory")
    parser.add_argument("--reference", type=Path, help="local roll.py output for checking the documented exception")
    parser.add_argument("--cpp", type=Path, help="CivSeedCPP executable")
    parser.add_argument("--large", type=int, default=0, help="longer C++ runs only, e.g. 4096")
    parser.add_argument("--latency", action="store_true", help="requires both --cpp and --scout")
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--repeats", type=int, default=3)
    args = parser.parse_args()
    if args.latency and not (args.cpp and args.scout):
        parser.error("--latency requires --cpp and --scout")
    if min(args.threads, args.repeats) < 1 or args.large < 0:
        parser.error("threads and repeats must be positive and large must be nonnegative")
    args.out.mkdir(exist_ok=True, parents=True)
    if args.latency:
        latency(args)
    elif args.roll:
        roll(args)
    elif args.scout:
        require(not (args.out / "scout.csv").exists(), args.out)
        run_scout(args)
    elif args.cpp:
        run_cpp(args)
    else:
        summary(args.out)


if __name__ == "__main__":
    main()
