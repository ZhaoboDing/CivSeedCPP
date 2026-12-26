"""Compare full Lakes GPU scans to CPU and ridge-only DirectCompute scans."""
import argparse
import csv
import hashlib
from pathlib import Path
import random
import statistics
import subprocess
import time


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--threads', type=int, default=16)
    p.add_argument('--batch', type=int, default=256)
    p.add_argument('--rounds', type=int, default=3)
    args = p.parse_args()
    order = random.Random(314)
    with args.output.open('x', newline='') as f:
        writer = csv.writer(f)
        writer.writerow('size count min_land round threads batch backend seconds rate matched rejected_base gpu_rejected upload readback sha256'.split())
        for size, n, limit in [('tiny',8192,1995),('standard',4096,4082),('huge',4096,6360)]:
            for land in (0,limit):
                samples = {key:[] for key in ('cpu','ridges','terrain')}
                expected = None
                for trial in range(1,args.rounds+1):
                    backends = list(samples)
                    order.shuffle(backends)
                    for backend in backends:
                        cmd = [args.exe.resolve(),'scan','100000','--count',str(n),'--map','lakes','--size',size,
                               '--mode','secret-societies','--min-land',str(land),'--threads',str(args.threads),
                               '--backend',backend,'--batch-size',str(args.batch),'--stats']
                        start = time.perf_counter()
                        r = subprocess.run(cmd, capture_output=True, check=True)
                        dt = time.perf_counter()-start
                        stats = {k:int(v) for k,v in (x.split('=') for x in r.stderr.decode().split())}
                        digest = hashlib.sha256(r.stdout).hexdigest()
                        key = (digest,stats['matched'],{k:v for k,v in stats.items() if k.startswith('rejected_')})
                        if expected is not None and key != expected:
                            raise ValueError(f"outputs differ: {size} {land} {backend}")
                        expected = key
                        if stats['gpu_maps'] != (0 if backend=='cpu' else n):
                            raise ValueError("wrong backend")
                        rejected = stats.get('rejected_base',0)
                        if backend=='terrain' and (stats['terrain_maps']!=n or stats['gpu_rejected']!=rejected):
                            raise ValueError("GPU filtering mismatch")
                        writer.writerow([size,n,land,trial,args.threads,args.batch,backend,dt,n/dt,stats['matched'],
                                         rejected,stats.get('gpu_rejected',0),stats.get('upload_bytes',0),
                                         stats.get('readback_bytes',0),digest])
                        f.flush()
                        samples[backend].append(n/dt)
                print(size,n,land,{k:round(statistics.median(v)) for k,v in samples.items()},flush=True)


if __name__ == '__main__':
    main()
