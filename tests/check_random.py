"""Differential tests for sync RNG, player pools, full maps and post-resource draws."""
import argparse
import csv
import gzip
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parent))
from random_reference import ROOT, resolver
from check_scan import summarize


def check_players(result, players):
    expected = {k:players[k] for k in ("majors","minors","ids","barbarians","hidden_city_state_slots")}
    final = players["game_rng_after_resolution"]
    expected.update(game_calls=final["draws"],game_state=final["seed"])
    for key,value in expected.items():
        if result[key] != value:
            raise AssertionError(f"{key} expected={value} actual={result[key]}")


def check_pool(args):
    resolve, info = resolver(args.reference)
    print("Leader order:",info["source"],info.get("language"))
    coverage = set()
    states = set()
    for human in ("random","LEADER_VICTORIA_ALT"):
        cmd = [args.cli,"players",str(args.first),"--count",str(args.count),"--leader",human]
        with subprocess.Popen(cmd,stdout=subprocess.PIPE) as proc:
            try:
                for seed in range(args.first,args.first+args.count):
                    result = json.loads(proc.stdout.readline())
                    if result["game_seed"] != seed:
                        raise AssertionError("missing or out-of-order game seed")
                    expected = resolve(seed,human)
                    check_players(result,expected)
                    coverage.update(p["leader"] for p in result["majors"])
                    states.update(p["civ"] for p in result["minors"])
                if proc.stdout.readline() or proc.wait():
                    raise AssertionError("unexpected result count or process failure")
            except Exception as exc:
                proc.kill()
                raise RuntimeError(f"{human} game seed {seed}") from exc
        print(human,args.count,"rosters matched")
    print(len(coverage),"leaders and",len(states),"active city-states covered")


def check_grid(stage, actual, expected):
    for key, values in expected.items():
        if actual[key] == values:
            continue
        for i,(a,b) in enumerate(zip(values,actual[key])):
            if a != b:
                raise AssertionError(f"{stage} {key} ({i%60},{i//60}) expected={a} cpp={b}")
        raise AssertionError(f"{stage} {key} array length mismatch")


def check_trace(path,d):
    with path.open() as fp:
        next(fp)
        trace = d["players"]["trace"]
        for i,(bound,value,before,label) in enumerate(trace):
            after = trace[i+1][2] if i+1 < len(trace) else d["players"]["game_rng_after_resolution"]["seed"]
            expected = ["game",str(i+1),label,str(bound),str(bound&65535),str(value),str(after)]
            row = fp.readline().rstrip("\n").split("\t")
            if row[:2]+row[3:] != expected:
                raise AssertionError(f"resolution {before=} {expected=} {row=}")
        start = d.get("trace_start",d["pre_calls"])
        for _ in range(start):
            next(fp)
        for i,(stream,bound,effective,label,value,state) in enumerate(d["trace"],start+1):
            expected = [stream,str(i),label or "",str(bound),str(effective),str(value),str(state)]
            row = fp.readline().rstrip("\n").split("\t")
            if row[:2]+row[3:] != expected:
                raise AssertionError(f"map draw {i} {expected=} {row=}")
        if fp.readline():
            raise AssertionError("extra RNG calls")


def check_generation(cli, d, draws):
    cmd = [cli,"lakes",str(d["seed"]),"--game-seed",str(d["game_seed"]),"--leader",d["human"]]
    if d.get("mode"):
        cmd.extend(["--mode",d["mode"]])
    else:
        cmd.extend(["--resource-set",d.get("resource_set","ley-lines")])
    for name,value in d.get("options",{}).items():
        cmd.extend(["--"+name.replace("_","-"),str(value)])
    before = json.loads(subprocess.check_output(cmd+["--until","resources"]))
    check_players(before,d["players"])
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder)/"rng.tsv"
        result = json.loads(subprocess.check_output(cmd+(["--trace",path] if draws else [])))
        if draws:
            check_trace(path,d)
    check_grid("resources",before,d["before"])
    if (before["calls"],before["next_state"]) != (d["pre_calls"],d["pre_state"]):
        raise AssertionError("pre-start map RNG mismatch")
    check_players(result,d["players"])
    for key in ("calls","next_state"):
        if result[key] != d[key]:
            raise AssertionError(f"{key} expected={d[key]} cpp={result[key]}")
    return result


def check_final(result,d):
    check_grid("goodies",result,d["fields"])
    if result["starts"] != d["starts"]:
        raise AssertionError(f"starts expected={d['starts']} cpp={result['starts']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",nargs="?",type=Path)
    parser.add_argument("--cli",default="build/civseed.exe")
    parser.add_argument("--reference",type=Path,default=ROOT)
    parser.add_argument("--draws",action="store_true")
    parser.add_argument("--first",type=int,default=0)
    parser.add_argument("--count",type=int,default=0,help="additional consecutive game seeds per human setting")
    args = parser.parse_args()
    if args.count:
        check_pool(args)
    if not args.folder:
        if not args.count:
            parser.error("supply a folder or --count")
        return
    files = sorted(args.folder.glob("*.gz"))
    if not files:
        parser.error("no compressed sessions found")
    failures = checkpoints = game_calls = draws = kupe = 0
    starts = set()
    resources = set()
    games = {}
    sets = set()
    leaders, civs, states = set(), set(), set()
    for path in files:
        with gzip.open(path) as fp:
            d = json.load(fp)
        try:
            actual = check_generation(args.cli,d,args.draws)
            checkpoints += 1
            game_calls += actual["game_calls"]
            draws += len(d["trace"])
            check_final(actual,d)
            kupe += any(p["leader"]=="LEADER_KUPE" for p in actual["majors"])
            leaders.update(p["leader"] for p in actual["majors"])
            civs.update(p["civ"] for p in actual["majors"])
            states.update(p["civ"] for p in actual["minors"])
            if d["seed"] == 1223 and d["human"] == "LEADER_VICTORIA_ALT":
                starts.add(actual["starts"][0][1])
                resources.add(tuple(actual["resource"]))
                if 0 <= d["game_seed"] < 14:
                    row = summarize(dict(d["fields"],starts=d["starts"]),1223,d["game_seed"],"victoria")
                    games[d["game_seed"]] = list(map(str,row))
                    sets.add(d.get("resource_set","ley-lines"))
        except AssertionError as exc:
            failures += 1
            print(path,d["seed"],d["game_seed"],d["human"],exc,flush=True)
    print(f"{checkpoints}/{len(files)} matched through resources, rosters and RNG states")
    print(f"{len(files)-failures}/{len(files)} matched final maps and starts, {kupe} with Kupe")
    print(len(civs),"civilizations,",len(leaders),"leaders,",len(states),"city-states")
    if len(games) == 14:
        if len(sets) != 1:
            raise ValueError("mixed resource sets in scan corpus")
        for threads in (1,4):
            cmd = [args.cli,"scan-games","1223","--leader","victoria","--game-seed","0",
                   "--count","14","--threads",str(threads),"--resource-set",next(iter(sets))]
            rows = list(csv.reader(subprocess.check_output(cmd,text=True).splitlines()))
            if rows[1:] != [games[i] for i in range(14)]:
                raise AssertionError("cached search differs from full Python sessions")
        print("14 cached game seeds matched full sessions with 1 and 4 threads")
    if args.draws:
        print(f"{game_calls} setup draws and {draws} recorded map draws matched")
    if starts:
        print("Victoria map 1223:",len(starts),"distinct human starts,",len(resources),"resource layouts")
    raise SystemExit(int(failures != 0))


if __name__ == "__main__":
    main()
