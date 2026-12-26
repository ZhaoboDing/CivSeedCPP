"""Prepare two CPU optimizations in a disposable source tree, or compare them to release."""
import argparse
import csv
from pathlib import Path
import shutil
import statistics

import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from scan import CASES, run

ROOT = Path(__file__).resolve().parents[1]
CHANGES = {
    "wonders.cpp": [
        ("Grid existing, frozen;", "Grid existing, near_ice;"),
        ("for (int p : frozen) if (w.distance(i,p) <= std::min(w.N/256,24)) return false;",
         "if (near_ice[i]) return false;"),
        ("""    Wonders placement{*this,{},{}};
    for (int i = 0; i < N; ++i) if (feature[i] == ice) placement.frozen.push_back(i);""",
         """    Wonders placement{*this,{},grid(0)};
    // The ice exclusion radius is identical for all four water wonders.
    Grid queue;
    for (int i=0; i<N; ++i) if (feature[i]==ice) {
        placement.near_ice[i]=1;
        queue.push_back(i);
    }
    std::size_t head=0;
    for (int d=0; d<std::min(N/256,24) && head<queue.size(); ++d) {
        const auto end=queue.size();
        while (head<end) {
            int i=queue[head++];
            for (int j : neighbors(i)) if (j>=0 && !placement.near_ice[j]) {
                placement.near_ice[j]=1;
                queue.push_back(j);
            }
        }
    }"""),
    ],
    "regions.hpp": [
        ("bool exclude = false", "const Grid* sorted_starts = nullptr"),
    ],
    "regions.cpp": [
        ("bool exclude) const", "const Grid* sorted_starts) const"),
        ("""    if (exclude) {
        Grid sorted = w.starts;
        std::sort(sorted.begin(),sorted.end());""", "    if (sorted_starts) {"),
        ("for (int p : sorted)", "for (int p : *sorted_starts)"),
        ("void Regions::plan_minors() {", """void Regions::plan_minors() {
    Grid sorted = w.starts;
    std::sort(sorted.begin(),sorted.end());"""),
        ("fertility(i,nullptr,true)", "fertility(i,nullptr,&sorted)"),
    ],
}


def prepare(out):
    out.mkdir(parents=True, exist_ok=False)
    shutil.copyfile(ROOT/"CMakeLists.txt", out/"CMakeLists.txt")
    for name in ("src", "include", "tests"):
        shutil.copytree(ROOT/name, out/name)
    for name, changes in CHANGES.items():
        path = out/"src"/name
        source = path.read_text(encoding="utf-8")
        for before, after in changes:
            if source.count(before) != 1:
                raise RuntimeError(f"Update anchor in {name}: {before}")
            source = source.replace(before, after)
        path.write_text(source, encoding="utf-8")


def compare(baseline, variant, output, long_lakes):
    binaries = [baseline.resolve(), variant.resolve()]
    with output.open("x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("mode map size seed count round threads variant seconds seeds_per_s hits csv_sha256".split())
        cases = [(*CASES[3][:-1], 32768)] if long_lakes else CASES
        for case in cases:
            for exe in binaries:
                run(exe, case, 16, 128)
            rates = [[], []]
            expected = None
            for trial in range(6):
                for k in (trial%2, 1-trial%2):
                    elapsed, hits, digest = run(binaries[k], case, 16, case[-1])
                    if expected is not None and digest != expected:
                        raise RuntimeError(f"output mismatch: {case}")
                    expected = digest
                    rate = case[-1]/elapsed
                    rates[k].append(rate)
                    writer.writerow([*case, trial+1, 16, ("baseline","experiment")[k], elapsed, rate, hits, digest])
                    f.flush()
            a, b = map(statistics.median, rates)
            print(*case, round(a), round(b), round(b/a,3), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(required=True)
    prep = subs.add_parser("prepare")
    prep.add_argument("out", type=Path)
    prep.set_defaults(func=lambda a: prepare(a.out))
    test = subs.add_parser("compare")
    for key in ("baseline", "variant", "output"):
        test.add_argument(key, type=Path)
    test.add_argument("--long-lakes", action="store_true")
    test.set_defaults(func=lambda a: compare(a.baseline, a.variant, a.output, a.long_lakes))
    args = parser.parse_args()
    args.func(args)
