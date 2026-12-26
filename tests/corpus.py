"""Capture and compare the two fixed Tiny Lakes rosters with isolated reference processes."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent


def cases():
    common = [(2040225286,2040225285), (12345,777), (-1,0), (-2147483648,1)]
    lincoln = common + [(i,i-1) for i in range(13)]
    lincoln += [((i*2654435761) & 0xffffffff,i*37) for i in range(1,85)]
    victoria = common + [(i,i-1) for i in range(54)]
    victoria += [(i,i-1) for i in (82,109,137,158,322,398,423,827,835,1087,1113,1223,
                                    1312,1448,1494,1547,1694,1707)]
    for leader, pairs in (("lincoln",lincoln),("victoria",victoria)):
        for seed, game in pairs:
            yield leader, seed, game


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for the compressed captures")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--cli", default="build/civseed.exe")
    parser.add_argument("--reference", type=Path, default=HERE.parents[1]/"civ6-seed-scout")
    parser.add_argument("--limit", type=int, help="smoke test only, first N sessions")
    args = parser.parse_args()
    if args.workers <= 0 or (args.limit is not None and args.limit <= 0):
        parser.error("workers and limit must be positive")
    args.output.mkdir(parents=True, exist_ok=False)
    for leader in ("lincoln","victoria"):
        (args.output/leader).mkdir()

    def capture(case):
        leader, seed, game = case
        path = args.output/leader/f"{seed}.gz"
        cmd = [sys.executable,"-B",HERE/"lakes_reference.py",str(seed),str(game),path,
               "--leader",leader,"--reference",args.reference]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        print("captured",leader,seed,flush=True)
        return path

    with ThreadPoolExecutor(args.workers) as pool:
        paths = list(pool.map(capture,list(cases())[:args.limit]))
    subprocess.run([sys.executable,"-B",HERE/"check_map.py","--cli",args.cli,"--draws",*paths],check=True)
    if args.limit is None:
        for leader,count in (("lincoln",13),("victoria",54)):
            subprocess.run([sys.executable,"-B",HERE/"check_scan.py",args.output/leader,
                            "--leader",leader,"--cli",args.cli,"--count",str(count)],check=True)


if __name__ == "__main__":
    main()
