"""Compare complete MapDump JSON against a previous build, including RNG states."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    args = parser.parse_args()
    cases = Path(__file__).resolve().parents[1]/"tests"/"live_profiles.txt"
    maps = tiles = 0
    for line in cases.read_text().splitlines():
        script, size, seed, _ = line.split()
        for offset in (0, 200000, 200001, 200002):
            options = ["generate", str(int(seed)+offset), "--game-seed", str(int(seed)-1),
                       "--size", size, "--map", script, "--detail", "mapdump"]
            if offset:
                options += ["--world-age", "4", "--rainfall", "4", "--resources", "4",
                            "--temperature", "4", "--sea-level", "4", "--mode", "apocalypse", "--start", "2"]
            else:
                options += ["--mode", "secret-societies"]
            before, after = [subprocess.check_output([exe.resolve(), *options]) for exe in (args.before, args.after)]
            if before != after:
                a, b = json.loads(before), json.loads(after)
                raise RuntimeError((options, [k for k in a if a[k]!=b.get(k)]))
            world = json.loads(after)
            tiles += len(world["terrain"])
            maps += 1
    print(maps, "maps,", tiles, "tiles, byte-identical JSON")


if __name__ == "__main__":
    main()
