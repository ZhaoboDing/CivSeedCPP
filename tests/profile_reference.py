"""Development only. Capture a Seed Scout XP2 session or compare a saved profile offline."""
import argparse
import gzip
from itertools import groupby
import json
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from lakes_reference import HOOKS
from random_reference import ROOT, resolver
from session_trace import ObserveHost, resource_set

SIZES = ("duel", "tiny", "small", "standard", "large", "huge")
DEFAULTS = dict(world_age=1, resources=3, start=3, temperature=2, rainfall=2, sea_level=2)
FIELDS = ("terrain", "area", "continent", "feature", "river_w", "river_nw", "river_ne",
          "river_w_flow", "river_nw_flow", "river_ne_flow", "cliff_w", "cliff_nw", "cliff_ne",
          "coastal_lowland", "resource", "resource_count", "improvement")


def mirror_hooks(session):
    # Seed Scout has no binding for this setter. Mirror calls it after setting each
    # terrain and before recalculating water bodies. Flag these snapshots as adapted.
    def set_continent(index, value):
        i, c = int(index), int(value)
        session.world.continent[i] = c if session.world.terrain[i] < 15 else -1
        session.world.continent_objects.add(c)

    session.L.register("SetContinent", set_continent)
    session.L.run("""
        function TerrainBuilder.SetContinentType(p,c) SetContinent(p:GetIndex(),c) end
        -- The Python host exposes a lookup proxy with length zero. The game
        -- gives Mirror the size of the XP2 continent table (43 entries).
        local n = 0
        for row in GameInfo.Continents() do n = n+1 end
        local draw = TerrainBuilder.GetRandomNumber
        function TerrainBuilder.GetRandomNumber(limit, label)
            if limit == 0 and (label == "Mirror - Continent #1" or label == "Mirror - Continent #2") then
                limit = n
            end
            return draw(limit, label)
        end
        local rivers = AddMirroredRivers
        function AddMirroredRivers() Snapshot("continents") rivers() Snapshot("rivers") end
        local lakes = AddMirroredLakes
        function AddMirroredLakes(n) lakes(n) Snapshot("lakes") end
    """)


def capture(args):
    os.environ["MAPGEN_NO_FASTNATIVES"] = "1"
    sys.path.insert(0, str(args.reference / "seedscout/mapgen"))
    resolve, _ = resolver(args.reference)
    import session
    size = SIZES.index(args.size) + 1
    game = args.game_seed if args.game_seed is not None else args.seed - 1
    majors = args.players if args.players is not None else 2*size
    minors = args.city_states if args.city_states is not None else 3*size
    players = resolve(game, args.leader, majors, minors)
    mirror = args.script == "Mirror"
    options = dict(DEFAULTS)
    if mirror:
        options["start"] = 1
    options.update(args.options)
    script = "XP2:" + ("BalanceMaps/" if mirror else "") + args.script + ".lua"
    # Seed Scout normally hardcodes WrapX=True. Honor GetMapInitData before
    # the reference host builds its neighbor tables and binds native callbacks.
    flat = args.script in ("InlandSea", "Tilted_Axis")
    factory = session.World

    def make_world(*a, **kw):
        if flat:
            kw["wrap_x"] = False
        return factory(*a, **kw)

    from unittest.mock import patch
    with patch.object(session, "World", make_world):
        s = session.Session(script, "MAPSIZE_"+args.size.upper(), args.seed, game,
                            players=players, map_cfg=options.copy(), post_mods="none",
                            city_state_defaults="config_db", native_fractal=True)
    observer = ObserveHost(s)
    s.frac_host = observer
    s.build_lua()
    s.L.run_file(s.script_path)
    stages, plots, picks = {}, [], []

    def snapshot(stage):
        data = {k: a.astype(int).tolist() for k, a in s.world.snapshot().items()}
        stages[stage] = dict(calls=s.rng.map.calls, **data)

    def save(grid):
        if isinstance(grid, list):
            grid = dict(enumerate(grid, 1))
        plots.extend(int(grid.get(i, -1)) for i in range(s.world.n))

    s.L.register("Snapshot", snapshot)
    s.L.register("Selection", lambda key, i: picks.append((key, int(i), s.rng.map.calls)))
    s.L.register("SavePlots", save)
    s.L.run(HOOKS)
    if mirror:
        mirror_hooks(s)
    s.rng.map.seed = args.seed & 0xffffffff
    s.rng.trace.clear()
    s.L.call("GenerateMap")
    snapshot("goodies")
    stages["plots"]["plots"] = plots
    starts = sorted([int(k), int(v)] for k, v in s.setup.start_plot.items())
    draws = [(key, sum(1 for _ in run)) for key, run in groupby(
        (row[3] or "", row[1]) for row in s.rng.trace)]
    return dict(script=args.script, size=args.size, seed=args.seed, game_seed=game,
                leader=args.leader, majors=majors, minors=minors, options=options, adapted=mirror or flat,
                stages=stages, picks=picks, starts=starts, fields=observer.stages,
                draws=draws, players=players, resource_set=resource_set(s))


def compare(cli, data, stages):
    command = [cli, "generate", str(data["seed"]), "--map", data["script"]+".lua",
               "--size", data["size"], "--game-seed", str(data["game_seed"]),
               "--leader", data["leader"], "--players", str(data["majors"]),
               "--city-states", str(data["minors"]), "--resource-set", data["resource_set"]]
    for key, value in data["options"].items():
        command.extend(["--"+key.replace("_", "-"), str(value)])
    for stage, snapshot in data["stages"].items():
        if not stages and stage != "goodies":
            continue
        result = json.loads(subprocess.check_output(command+["--until", stage]))
        roster = data["players"]
        for key in ("majors", "minors", "ids", "hidden_city_state_slots"):
            if result[key] != roster[key]:
                raise ValueError(f"{key} differs")
        game = roster["game_rng_after_resolution"]
        if result["game_calls"] != game["draws"] or result["game_state"] != game["seed"]:
            raise ValueError("game RNG differs")
        keys = ("plots",) if stage == "plots" else FIELDS
        if result["calls"] != snapshot["calls"]:
            raise ValueError(f"{stage} map draws {result['calls']} vs {snapshot['calls']}")
        for key in keys:
            actual, expected = result[key], snapshot[key]
            if len(actual) != len(expected):
                raise ValueError(f"{stage} {key} length mismatch")
            if actual != expected:
                diff = [i for i, val in enumerate(actual) if val != expected[i]]
                i = diff[0]
                raise ValueError(f"{stage} {key} differs at {len(diff)} tiles, first {i} "
                                 f"({i%result['width']}, {i//result['width']}) "
                                 f"C++ {actual[i]} vs Python {expected[i]}")
        if stage == "goodies" and result["starts"] != data["starts"]:
            raise ValueError(f"starts {result['starts']} vs {data['starts']}")


def digest(data):
    """Word-wise regression checksum of the final grids, map draws and all assigned slots."""
    result = 14695981039346656037
    final = data["stages"]["goodies"]

    def add(value):
        nonlocal result
        result = ((result ^ (value & 0xffffffff)) * 1099511628211) & 0xffffffffffffffff

    add(final["calls"])
    for key in FIELDS:
        for value in final[key]:
            add(value)
    for player, tile in data["starts"]:
        add(player)
        add(tile)
    return result


def matrix(args):
    """Keep native host sessions isolated and reuse completed snapshots on a rerun."""
    args.directory.mkdir(parents=True, exist_ok=True)
    cases = Path(__file__).with_name("profiles.txt").read_text(encoding="ascii").splitlines()
    failed = 0
    for case in cases:
        script, size, checksum = case.split()
        name = Path(script).stem
        path = args.directory / f"{name}-{size}-12345.gz"
        try:
            if not path.exists():
                options = {"start": 2} if name == "Mirror" else {}
                subprocess.run([sys.executable, "-B", __file__, "capture", name, size, "12345",
                                str(path), "--options", json.dumps(options), "--reference",
                                str(args.reference)], check=True)
            with gzip.open(path, "rt") as inp:
                data = json.load(inp)
            if (data["script"], data["size"], data["seed"], data["game_seed"]) != (name, size, 12345, 12344):
                raise ValueError("wrong profile in cache")
            if data["resource_set"] != "ley-lines":
                raise ValueError("the regression matrix requires the XP2 Secret Societies cache")
            compare(args.cli.resolve(), data, args.stages)
            if digest(data) != int(checksum, 16):
                raise ValueError("reference differs from the recorded regression digest")
        except (OSError, EOFError, ValueError, subprocess.CalledProcessError) as exc:
            print(path, exc, flush=True)
            failed += 1
    print(f"{len(cases)-failed}/{len(cases)} profiles matched")
    if failed:
        raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    save = commands.add_parser("capture")
    save.add_argument("script", help="XP2 file stem, e.g. Continents_Islands")
    save.add_argument("size", choices=SIZES)
    save.add_argument("seed", type=int)
    save.add_argument("out", type=Path)
    save.add_argument("--game-seed", type=int)
    save.add_argument("--leader", default="random")
    save.add_argument("--players", type=int)
    save.add_argument("--city-states", type=int)
    save.add_argument("--options", type=json.loads, default={})
    save.add_argument("--reference", type=Path, default=ROOT)
    batch = commands.add_parser("matrix")
    batch.add_argument("cli", type=Path)
    batch.add_argument("directory", type=Path)
    batch.add_argument("--reference", type=Path, default=ROOT)
    batch.add_argument("--stages", action="store_true")
    checksum = commands.add_parser("digest")
    checksum.add_argument("snapshots", nargs="+", type=Path)
    check = commands.add_parser("compare")
    check.add_argument("cli", type=Path)
    check.add_argument("snapshots", nargs="+", type=Path)
    check.add_argument("--stages", action="store_true")
    args = parser.parse_args()
    if args.action == "matrix":
        return matrix(args)
    if args.action == "capture":
        data = capture(args)
        with gzip.open(args.out, "xt", compresslevel=1) as out:
            json.dump(data, out, separators=(",", ":"))
        return
    failed = 0
    for path in args.snapshots:
        with gzip.open(path, "rt") as inp:
            data = json.load(inp)
        if args.action == "digest":
            print(data["script"]+".lua", data["size"], f"{digest(data):016x}")
            continue
        try:
            compare(args.cli.resolve(), data, args.stages)
        except (ValueError, subprocess.CalledProcessError) as exc:
            print(path, exc)
            failed += 1
    if args.action == "digest":
        return
    print(f"{len(args.snapshots)-failed}/{len(args.snapshots)} matched")
    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
