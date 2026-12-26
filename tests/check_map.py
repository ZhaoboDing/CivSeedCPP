"""Check C++ maps against the staged captures from lakes_reference.py."""
import argparse
import gzip
import json
from pathlib import Path
import subprocess
import tempfile


def trace_diff(cmd, data, end):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "draws.tsv"
        subprocess.run(cmd+["--trace", path], stdout=subprocess.DEVNULL, check=True)
        with path.open() as fp:
            next(fp)
            for _ in range(data["prefix"]):
                next(fp)
            for seq, row in enumerate(data["trace"][:end-data["prefix"]], data["prefix"]+1):
                stream, bound, effective, label, value, state = row
                line = fp.readline().rstrip("\n").split("\t")
                expected = [stream, label or "", str(bound), str(effective), str(value), str(state)]
                if len(line) != 8 or line[1] != str(seq) or line[:1]+line[3:] != expected:
                    return f"draw {seq}: expected={expected} cpp={line}"
            if fp.readline():
                return "extra draw(s)"
    return ""


def compare(cli, data, until, all_draws):
    fields = {}
    for name, delta in data["stages"].items():
        fields.update(delta)
        cmd = [cli, "lakes", str(data["seed"]), "--game-seed", str(data["game_seed"]), "--until", name]
        cmd.extend(["--roster","fixed","--leader",data.get("leader","lincoln")])
        cmd.extend(["--resource-set",data.get("resource_set","ley-lines")])
        result = json.loads(subprocess.check_output(cmd))
        diff = []
        if result["stage"] != name or result["leader"] != data.get("leader","lincoln"):
            diff.append("wrong stage or leader")
        for key, expected in fields.items():
            actual = result.get(key)
            if actual != expected:
                if isinstance(actual, list) and len(actual) == len(expected):
                    ix = [i for i, (a,b) in enumerate(zip(expected, actual)) if a != b]
                    i = ix[0]
                    location = f"entry {i}" if key == "starts" else f"({i%60},{i//60})"
                    diff.append(f"{key}: {len(ix)} differences, {location} expected={expected[i]} cpp={actual[i]}")
                else:
                    diff.append(f"{key}: expected={str(expected)[:40]} cpp={str(actual)[:40]}")
        if diff or (name == until and all_draws):
            draw = trace_diff(cmd, data, fields["calls"]+fields["game_calls"])
            if draw:
                diff.append(draw)
        if diff:
            return f"{name} " + " | ".join(diff)
        if name == until:
            return ""
    raise ValueError(until)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+")
    parser.add_argument("--cli", default="build/civseed.exe")
    parser.add_argument("--until", default="goodies")
    parser.add_argument("--draws", action="store_true")
    args = parser.parse_args()
    failures = 0
    for path in args.captures:
        with gzip.open(path) as fp:
            data = json.load(fp)
        error = compare(args.cli,data,args.until,args.draws)
        if error:
            failures += 1
            print(path, f"map={data['seed']} game={data['game_seed']} leader={data.get('leader','lincoln')}", error)
    print(f"{len(args.captures)-failures}/{len(args.captures)} matched through {args.until}")
    raise SystemExit(int(failures != 0))
