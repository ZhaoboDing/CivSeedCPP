"""Compare tile arrays and RNG state between two compare_stages executables."""
import struct
import subprocess
import sys

def compare(old, new):
    maps = tiles = 0
    with subprocess.Popen([old], stdout=subprocess.PIPE) as a, subprocess.Popen([new], stdout=subprocess.PIPE) as b:
        for _ in range(103 * 20 * 2):
            head = a.stdout.read(32)
            if len(head) != 32 or head != b.stdout.read(32):
                raise ValueError(f"header/RNG difference after {maps} maps")
            script, size, seed, stage, n, state, draws = struct.unpack("=6IQ", head)
            for name in ("continent", "area", "water_size", "terrain", "feature"):
                left, right = a.stdout.read(4*n), b.stdout.read(4*n)
                if len(left) != 4*n or left != right:
                    cell = next((i//4 for i,(x,y) in enumerate(zip(left,right)) if x != y), -1)
                    raise ValueError((script,size,seed,stage,name,cell))
            if stage == 3:
                maps += 1
                tiles += n
        if a.stdout.read(1) or b.stdout.read(1) or a.wait() or b.wait():
            raise ValueError("unexpected probe termination")
    print(maps, "maps,", tiles, "tiles, continents and volcanoes match")

if __name__ == "__main__":
    compare(*sys.argv[1:])
