"""One isolated, unmodified Session.run with players resolved in the same way as roll.py."""
import argparse
import gzip
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2] / "civ6-seed-scout"


def resolver(reference):
    sys.path.insert(0, str(reference / "seedscout/mapgen/setup"))
    import resolve_players as rp
    import leader_values
    db = rp.default_gameplay_db()
    data = rp.Data(db)
    order, info = leader_values.auto(db)

    def resolve(seed, human, majors=4, minors=6):
        players = [{"leader": None} for _ in range(majors)]
        players[0] = {"human": True, "leader": human if human != "random" else None}
        return rp.resolve(seed, players, minors, data, order)
    return resolve, info


def capture(args):
    os.environ["MAPGEN_NO_FASTNATIVES"] = "1"
    resolve, info = resolver(args.reference)
    import session
    players = resolve(args.game_seed, args.human)
    s = session.Session("XP2:Lakes.lua", "MAPSIZE_TINY", args.map_seed, args.game_seed,
                        players=players, map_cfg=args.options,
                        post_mods="none", city_state_defaults="config_db", native_fractal=True)
    result = s.run()
    if result["stage"] != "done" or result["error"]:
        raise RuntimeError(result)
    before, n = s.pre_asp
    def snapshot(fields):
        return {k:v.astype(int).tolist() for k,v in fields.items()}
    if s.rng.game.calls:
        raise ValueError("map generator consumed game stream")
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from session_trace import resource_set
    trace_start = 0 if args.all_draws else n
    return dict(seed=args.map_seed, game_seed=args.game_seed, human=args.human, resource_set=resource_set(s),
                options=args.options, mode=args.mode,
                players=players, language=info.get("language"), before=snapshot(before),
                pre_calls=n, pre_state=s.rng.trace[n-1][5], calls=s.rng.map.calls,
                next_state=s.rng.map.seed, fields=snapshot(s.world.snapshot()),
                starts=sorted((int(k),int(v)) for k,v in s.setup.start_plot.items()),
                trace_start=trace_start, trace=[row[:6] for row in s.rng.trace[trace_start:]])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("map_seed", type=int)
    p.add_argument("game_seed", type=int)
    p.add_argument("out", type=Path)
    p.add_argument("--human", default="random")
    p.add_argument("--mode", help="CLI mode matching the current local gameplay cache")
    p.add_argument("--options", type=json.loads, default=dict(resources=3,start=3,world_age=1))
    p.add_argument("--all-draws", action="store_true", help="include map draws before starts as well")
    p.add_argument("--reference", type=Path, default=ROOT)
    args = p.parse_args()
    data = capture(args)
    with gzip.open(args.out, "xt", compresslevel=2) as fp:
        json.dump(data,fp,separators=(",",":"))
