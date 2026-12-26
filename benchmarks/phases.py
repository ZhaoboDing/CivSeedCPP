"""Compare timed stage runs with the CLI baseline. stage_ns is summed across workers."""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--threads", nargs="+", type=int, default=[1,16])
    args = parser.parse_args()
    cases = {}
    with args.baseline.open(newline="") as f:
        for row in csv.DictReader(f):
            key = tuple(row[k] for k in ("mode","map","size","seed","count"))
            cases[key] = row["csv_sha256"]
    with args.output.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("mode map size seed count threads stage calls stage_ns us_per_input pct".split())
        for key,digest in cases.items():
            mode, script, size, seed, count = key
            for n in args.threads:
                cmd = [args.exe.resolve(), mode, seed, "--map", script, "--size", size, "--mode",
                       "secret-societies", "--game-seed", "0", "--count", count, "--threads", str(n)]
                r = subprocess.run(cmd, capture_output=True, check=True)
                if hashlib.sha256(r.stdout).hexdigest() != digest:
                    raise RuntimeError(f"output mismatch {key} {n}")
                rows = [(label, int(calls), int(ns)) for label,calls,ns in
                        csv.reader(r.stderr.decode().splitlines())]
                total = sum(v for _,_,v in rows)
                if not rows or dict((k,v) for k,v,_ in rows).get("other") != int(count):
                    raise RuntimeError("missing samples")
                for label,calls,ns in sorted(rows, key=lambda r:-r[2]):
                    writer.writerow([*key,n,label,calls,ns,ns/1000/int(count),100*ns/total])
                f.flush()
                print(*key,n,"ok",flush=True)


if __name__ == "__main__":
    main()
