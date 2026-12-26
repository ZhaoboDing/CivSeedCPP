"""Compare the CLI with one real Seed Scout session. Requires the local game environment."""
import argparse
from itertools import groupby
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


class ObserveHost:
    """Record stage boundaries without consuming any random numbers."""
    def __init__(self, session):
        self.host = session.frac_host
        self.session = session
        self.stages = []

    def create(self, rng, w, h, grain, flags, rifts, xe, ye):
        start = len(rng.trace)
        field = self.host.create(rng, w, h, grain, flags, rifts, xe, ye)
        name = f"field{len(self.session.fracs)+1}"
        self.stages.append((name, start, len(rng.trace), (w, h, grain, flags, bool(rifts), xe, ye)))
        return field

    def build_ridges(self, rng, field, *args):
        start = len(rng.trace)
        self.host.build_ridges(rng, field, *args)
        fid = next(i for i, f in self.session.fracs.items() if f is field)
        self.stages.append((f"ridges{fid}", start, len(rng.trace), args))


def compare_trace(path, reference, stages):
    pos = 0
    with path.open() as fp:
        if fp.readline().split() != "stream call stage label bound effective result state".split():
            raise AssertionError("unexpected trace header")
        for name, start, stop, _ in stages:
            if start != pos:
                raise AssertionError(f"unexpected draws before {name}: {pos}..{start}")
            for i in range(start, stop):
                stream, bound, effective, label, value, state, _ = reference[i]
                expected = [stream, str(i+1), name, label, str(bound), str(effective), str(value), str(state)]
                actual = fp.readline().rstrip("\n").split("\t")
                if expected != actual:
                    raise AssertionError(f"first draw difference: session={expected} cpp={actual}")
            pos = stop
        if fp.readline():
            raise AssertionError(f"extra draws after {pos}")
    return pos


def roster(leader):
    if leader == "lincoln":
        return None
    return dict(majors=[
        dict(civ="CIVILIZATION_ENGLAND", leader="LEADER_VICTORIA_ALT"),
        dict(civ="CIVILIZATION_MACEDON", leader="LEADER_ALEXANDER"),
        dict(civ="CIVILIZATION_NUBIA", leader="LEADER_AMANITORE"),
        dict(civ="CIVILIZATION_GAUL", leader="LEADER_AMBIORIX")])


def resource_set(s):
    return "ley-lines" if any(row["ResourceType"] == "RESOURCE_LEY_LINE"
                              for row in s.gi.rows("Resources")) else "standard"


def compare_full(s, args, trace):
    result = json.loads(subprocess.check_output([
        args.cli, "lakes", str(args.map_seed), "--game-seed", str(args.game_seed),
        "--roster","fixed","--leader", args.leader, "--resource-set",resource_set(s),"--trace", trace]))
    for key, values in s.world.snapshot().items():
        expected = values.astype(int).tolist()
        if result[key] != expected:
            for i, (a,b) in enumerate(zip(expected, result[key])):
                if a != b:
                    raise AssertionError(f"{key} ({i%60},{i//60}) session={a} cpp={b}")
            raise AssertionError(f"{key} grid length")
    starts = sorted([int(k),int(v)] for k,v in s.setup.start_plot.items())
    if result["starts"] != starts:
        raise AssertionError(f"starts session={starts} cpp={result['starts']}")
    with trace.open() as fp:
        next(fp)
        for i, row in enumerate(s.rng.trace,1):
            stream, bound, effective, label, value, state, _ = row
            expected = [stream,str(i),label or "",str(bound),str(effective),str(value),str(state)]
            actual = fp.readline().rstrip("\n").split("\t")
            if actual[:2]+actual[3:] != expected:
                raise AssertionError(f"first draw difference: session={expected} cpp={actual}")
        if fp.readline():
            raise AssertionError("extra draws after session")
    print(f"PASS {args.leader} {args.map_seed}: {len(starts)} starts, {len(s.rng.trace)} draws")


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map_seed", type=int)
    parser.add_argument("game_seed", type=int)
    parser.add_argument("--leader", choices=["lincoln","victoria"], default="lincoln")
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--cli", type=Path, default=root / "build/civseed.exe")
    parser.add_argument("--reference", type=Path, default=root.parent / "civ6-seed-scout")
    args = parser.parse_args()
    os.environ["MAPGEN_NO_FASTNATIVES"] = "1"
    sys.path.insert(0, str(args.reference / "seedscout/mapgen"))
    import session
    s = session.Session("XP2:Lakes.lua", "MAPSIZE_TINY", args.map_seed, args.game_seed,
                        players=roster(args.leader),
                        map_cfg=dict(resources=3, start=3, world_age=1), post_mods="none",
                        city_state_defaults="config_db", native_fractal=True)
    observer = ObserveHost(s)
    s.frac_host = observer
    result = s.run()
    if result["stage"] != "done" or result["error"]:
        raise RuntimeError(result)

    with tempfile.TemporaryDirectory() as tmp:
        trace = Path(tmp) / "draws.tsv"
        data = json.loads(subprocess.check_output(
            [args.cli, "lakes-prefix", str(args.map_seed), "--game-seed", str(args.game_seed),
             "--trace", trace]))
        draws = compare_trace(trace, s.rng.trace, observer.stages[:7])
        if args.full:
            compare_full(s,args,Path(tmp)/"full.tsv")
    expected = (draws, s.rng.trace[draws-1][5], 0, args.game_seed & 0xffffffff, 60, 38, 5)
    actual = (data["calls"], data["next_state"], data["game_calls"], data["game_state"],
              data["width"], data["height"], len(data["heights"]))
    if expected != actual:
        raise AssertionError(f"prefix metadata: session={expected} cpp={actual}")
    for layer, actual_map in enumerate(data["heights"], 1):
        expected_map = s.fracs[layer].height_map()
        if expected_map.tolist() != actual_map:
            for y in range(38):
                for x in range(60):
                    if expected_map[y, x] != actual_map[y][x]:
                        raise AssertionError(f"layer={layer} x={x} y={y} "
                                             f"session={expected_map[y, x]} cpp={actual_map[y][x]}")
            raise AssertionError("incorrect output dimensions")

    name, start, _, spec = observer.stages[7]
    if name != "field6":
        raise AssertionError(f"unexpected next stage {name}")
    gap = s.rng.trace[draws:start]
    print(f"PASS {args.map_seed}/{args.game_seed}: 5 layers, {draws} draws, state={expected[1]}")
    print(f"Before field6 {spec}: gap={len(gap)}, state={s.rng.trace[start-1][5]}")
    for key, group in groupby(gap, key=lambda d: (d[0], d[3])):
        bounds = [draw[1] for draw in group]
        if len(set(bounds)) == 1:
            summary = f"constant {bounds[0]}"
        elif bounds == list(range(bounds[0], bounds[-1]-1, -1)):
            summary = f"{bounds[0]} down to {bounds[-1]}"
        else:
            summary = f"first bounds {bounds[:5]}"
        print(f"  {key}: {len(bounds)} calls, {summary}")


if __name__ == "__main__":
    main()
