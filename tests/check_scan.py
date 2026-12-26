"""Recompute search results from full reference maps, including rejected seeds."""
import argparse
import csv
import gzip
import json
from pathlib import Path
import subprocess
from collections import deque


def neighbors(i):
    y, x = divmod(i, 60)
    for dy in (-1, 0, 1):
        if 0 <= y+dy < 38:
            for dx in ((-1,1) if dy == 0 else ((0,1) if y % 2 else (-1,0))):
                yield (y+dy)*60 + (x+dx) % 60


def expected(path, seed, leader):
    with gzip.open(path) as fp:
        data = json.load(fp)
    if data["seed"] != seed or data.get("leader","lincoln") != leader:
        raise ValueError(f"incorrect profile or map seed in {path}")
    world = {}
    for delta in data["stages"].values():
        world.update(delta)
    return summarize(world, seed, 0, leader), data.get("resource_set","ley-lines")


def summarize(world,seed,game,leader):
    tiles = {i for i,f in enumerate(world["feature"]) if f == 45}
    start = dict(world["starts"]).get(0)
    if not tiles or start is None:
        return None
    ring = {j for i in tiles for j in neighbors(i)} - tiles
    resources = [world["resource"][j] for j in ring]
    queue = deque(tiles)
    dist = dict.fromkeys(tiles,0)
    while start not in dist:
        i = queue.popleft()
        for j in neighbors(i):
            if j not in dist:
                dist[j] = dist[i]+1
                queue.append(j)
    return [seed,game,leader,start,start%60,start//60,dist[start],resources.count(42),resources.count(43)]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--count", type=int, default=40)
    p.add_argument("--leader", default="victoria")
    p.add_argument("--cli", default="build/civseed.exe")
    args = p.parse_args()
    hits = []
    sets = set()
    for seed in range(args.first,args.first+args.count):
        row, resource_set = expected(args.folder/f"{seed}.gz", seed, args.leader)
        sets.add(resource_set)
        if row:
            hits.append(row)
    cmd = [args.cli, "scan", str(args.first), "--count", str(args.count), "--roster","fixed","--leader", args.leader]
    if len(sets) != 1:
        p.error("expected one resource set")
    cmd.extend(["--resource-set",next(iter(sets))])
    for threads, radius, horses, iron in [(1,100,0,0),(4,100,0,0),(4,4,0,0),(3,100,1,0),(2,100,0,1)]:
        output = subprocess.check_output(cmd+["--threads",str(threads),"--max-distance",str(radius),
                                              "--min-horses",str(horses),"--min-iron",str(iron)],text=True)
        rows = list(csv.reader(output.splitlines()))
        want = [list(map(str,row)) for row in hits if row[6]<=radius and row[7]>=horses and row[8]>=iron]
        if rows[1:] != want or not rows:
            raise AssertionError(f"{threads=} {radius=} {horses=} {iron=} expected={want} actual={rows}")
    print(f"{args.count} full reference maps, {len(hits)} hits, five scans passed")


if __name__ == "__main__":
    main()
