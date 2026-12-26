"""Generate a reproducible corpus. One native host per child process."""
import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
from random_reference import ROOT

VICTORIA = "LEADER_VICTORIA_ALT"
LINCOLN = "LEADER_ABRAHAM_LINCOLN"


def cases():
    for seed in (1222,0,-1,1,2,3,4,5,6,7,8,9,10,11,12,13):
        yield 1223,seed,VICTORIA
    for seed in (2040225285,-2147483648,4294967295,0,1,2,3,4,5,6,7,8,9,10,11,12):
        yield 2040225286,seed,"random"
    for i in range(64):
        yield (i*2654435761)&0xffffffff, (i*2246822519+19)&0xffffffff, ("random",VICTORIA,LINCOLN,"random")[i%4]
    for i in range(8):
        yield i,i-1,"LEADER_KUPE"
    for i in range(8):
        yield i,i-1,"LEADER_ELEANOR_FRANCE"
    # Remaining leaders, cross-civilization aliases and rare deep-water runs.
    yield 4,22,"LEADER_ELEANOR_ENGLAND"
    yield 1223,1222,"LEADER_QIN"
    yield 11,10,"LEADER_WU_ZETIAN"
    yield 23,23,"LEADER_ELEANOR_FRANCE"
    yield 22,22,"LEADER_KUBLAI_KHAN_CHINA"
    for seed in (1983,12016,12341):
        yield seed,seed-1,"LEADER_KUPE"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output",type=Path)
    parser.add_argument("--workers",type=int,default=4)
    parser.add_argument("--limit",type=int)
    parser.add_argument("--reference",type=Path,default=ROOT)
    parser.add_argument("--resume",action="store_true")
    args = parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=args.resume)
    def run(job):
        index,(seed,game,human) = job
        path = args.output / f"{index}.gz"
        if args.resume and path.exists():
            return
        cmd = [sys.executable,"-B",Path(__file__).with_name("random_reference.py"),
               str(seed),str(game),path,"--human",human,"--reference",args.reference]
        proc = subprocess.run(cmd,capture_output=True)
        if proc.returncode:
            raise RuntimeError((job,proc.stderr[-1200:]))
    with concurrent.futures.ThreadPoolExecutor(args.workers) as pool:
        list(pool.map(run,enumerate(list(cases())[:args.limit])))
    print("Reference sessions completed")


if __name__ == "__main__":
    main()
