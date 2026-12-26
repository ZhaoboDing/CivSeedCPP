"""Paired before/after CLI benchmarks with optional same-code synchronous control."""
import argparse
import csv
from pathlib import Path
import random
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from end_to_end import run


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('before', type=Path)
    p.add_argument('after', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--sync', type=Path)
    p.add_argument('--rounds', type=int, default=3)
    p.add_argument('--threads', type=int, default=16)
    p.add_argument('--batch', type=int, default=256)
    p.add_argument('--scale', type=int, default=1)
    p.add_argument('--maps-only', action='store_true')
    args = p.parse_args()
    order = random.Random(811)
    with args.output.open('x', newline='') as file:
        writer = csv.writer(file)
        writer.writerow('mode map size seed count trial threads version backend batch seconds seeds_per_s hits sha256'.split())
        for script, size, n, fixed in [('lakes','tiny',4096,1223), ('continents','standard',2048,100011),
                                       ('pangaea','huge',2048,100001)]:
            for vary_game in ([False] if args.maps_only else [False,True]):
                case = ('scan-games' if vary_game else 'scan', script, size, fixed if vary_game else 100000,
                        n*args.scale*(4 if vary_game else 1))
                methods = [('before','cpu'), ('after','cpu')]
                if not vary_game:
                    methods += [('before','gpu'), ('after','gpu')]
                    if args.sync:
                        methods.append(('sync','gpu'))
                samples = {m:[] for m in methods}
                expected = None
                for trial in range(1,args.rounds+1):
                    order.shuffle(methods)
                    for version, backend in methods:
                        dt, hits, digest = run(getattr(args, version),case,backend,args.batch,args.threads)
                        if expected is not None and expected!=digest:
                            raise ValueError(f'CSV mismatch {case} {version} {backend}')
                        expected = digest
                        rate = case[-1]/dt
                        samples[version,backend].append(rate)
                        writer.writerow([*case,trial,args.threads,version,backend,args.batch,dt,rate,hits,digest])
                        file.flush()
                print(*case, {str(k):round(statistics.median(v)) for k,v in samples.items()},flush=True)


if __name__ == '__main__':
    main()
