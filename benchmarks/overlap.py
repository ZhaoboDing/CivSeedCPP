"""Measure exposed collect time with identical resident data and split on/off.

Run with the native LLVM-MinGW toolchain from the project root. Source tree
files remain intact. Only the timed control executable is instrumented.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess
import time


def build(folder):
    source = Path("src/scan.cpp").read_text(encoding="utf8")
    source = "#include <chrono>\n#include <cstdio>\n#include <cstdlib>\n" + source
    for before, after in [
        ("Chunk a{},b{};", """Chunk a{},b{};
        using Clock=std::chrono::steady_clock;
        Clock::duration post_wait{},terrain_wait{};
        bool split=std::getenv("CIVSEED_SERIAL_TEST")==nullptr;"""),
        ("if (size>=std::max(32,", "if (split && size>=std::max(32,"),
        ("terrain_device->collect_post(post);", """auto start=Clock::now();
            terrain_device->collect_post(post);
            post_wait+=Clock::now()-start;"""),
        ("terrain_device->collect(data);", """auto start=Clock::now();
            terrain_device->collect(data);
            terrain_wait+=Clock::now()-start;"""),
        ("            publish();\n        }\n    }\n    if (device && !saved)", """            publish();
        }
        std::fprintf(stderr,"post_us=%lld terrain_us=%lld ",
            (long long)std::chrono::duration_cast<std::chrono::microseconds>(post_wait).count(),
            (long long)std::chrono::duration_cast<std::chrono::microseconds>(terrain_wait).count());
    }
    if (device && !saved)"""),
    ]:
        if source.count(before) != 1:
            raise ValueError("check instrumentation point: " + before)
        source = source.replace(before, after)
    probe = folder / "measure_overlap.cpp"
    probe.write_text(source, encoding="utf8")
    exe = folder / "measure_overlap.exe"
    subprocess.run(["clang++", "-Iinclude", "-Isrc", "-std=c++20", "-O3", "-static",
                    "-DCIVSEED_TERRAIN_GPU", '-DCIVSEED_VERSION="timing"',
                    "src/main.cpp", probe, folder / "libcivseed.a", "-ld3d11", "-ldxgi",
                    "-ld3dcompiler_47", "-o", exe], check=True)
    return exe.resolve()


def main():
    import os
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--count", type=int, default=4096)
    args = parser.parse_args()
    exe = build(args.build)
    with args.output.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("map size count trial split seconds post_us terrain_us post_upload post_readback sha256".split())
        for script,size in [("lakes","tiny"),("continents","standard"),("archipelago","standard")]:
            cmd = [exe,"scan","100000","--map",script,"--size",size,"--count",str(args.count),
                   "--threads","16","--mode","secret-societies","--backend","pipeline",
                   "--batch-size","256","--stats"]
            expected = None
            for index,split in enumerate([False, True, True, False]):
                env = dict(os.environ)
                env.pop("CIVSEED_SERIAL_TEST", None)
                if not split:
                    env["CIVSEED_SERIAL_TEST"] = "1"
                start = time.perf_counter()
                proc = subprocess.run(cmd, env=env, capture_output=True, check=True)
                elapsed = time.perf_counter()-start
                stats = dict(s.split("=") for s in proc.stderr.decode().split())
                signature = proc.stdout, {k:v for k,v in stats.items() if k.startswith("rejected_")}
                if expected is not None and expected != signature:
                    raise ValueError(f"output difference in {script}")
                expected = signature
                times = [stats[k] for k in ("post_us","terrain_us","post_upload","post_readback")]
                writer.writerow([script,size,args.count,index//2+1,int(split),elapsed,*times,
                                 hashlib.sha256(proc.stdout).hexdigest()])
                print(script, split, round(args.count/elapsed), *times[:2], flush=True)


if __name__ == "__main__":
    main()
