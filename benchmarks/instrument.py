"""Create a separate profiling build tree without modifying any generator sources."""
from pathlib import Path
import argparse
import shutil

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent

# Anchors are checked so a source change cannot silently mislabel timings.
EDITS = {
    "scan.cpp": [
        ("    auto seed = saved ?", """    probe::Evaluation evaluation;
    probe::Timer outer("other");
    probe::Timer phase(saved ? "copy" : "plots");
    auto seed = saved ?"""),
        ("    if (saved) world.reroll", """    phase.next("reroll_and_filter");
    if (saved) world.reroll"""),
        ("    world.run_until();", """    phase.next("scoring");
    world.run_until();"""),
        ("if (index >= size) return;", "if (index >= size) break;"),
        ("        };\n        std::vector<std::future", """            probe::flush();
        };
        std::vector<std::future"""),
        ("    q.validate();", "    q.validate();\n    probe::total.clear();\n    struct Reporter { ~Reporter() { probe::report(); } } reporter;"),
    ],
    "terrain.cpp": [
        ("    switch (step_) {", """    if (step_+1 >= std::size(stages)) return false;
    probe::Timer stage_timer(stages[step_+1]);
    switch (step_) {"""),
    ],
    "fractal.cpp": [
        ("    const int xe =", '    probe::Timer measure("fractal_fields");\n    const int xe ='),
    ],
    "ridges.cpp": [
        ("    const std::int64_t a =", '    probe::Timer measure("ridges");\n    const std::int64_t a ='),
    ],
    "wonders.cpp": [
        ("    std::array<Grid,std::size(rules)> candidates;",
         '    probe::Timer timer("wonder_candidates");\n    std::array<Grid,std::size(rules)> candidates;'),
        ("    highest_first(choices);", '    timer.next("wonder_placement");\n    highest_first(choices);'),
    ],
    "starts.cpp": [
        ("    Regions regions(*this,n);", '    probe::Timer timer("major_regions");\n    Regions regions(*this,n);'),
        ("    Selection selection{", '    timer.next("major_select");\n    Selection selection{'),
        ('    rng.map.set_stage("biases");', '    timer.next("major_bias_resources");\n    rng.map.set_stage("biases");'),
        ("    regions.plan_minors();", '    timer.next("minor_regions");\n    regions.plan_minors();\n    timer.next("minor_select");'),
        ('    rng.map.set_stage("minor-biases");', '    timer.next("minor_bias_ocean");\n    rng.map.set_stage("minor-biases");'),
    ],
}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("destination", type=Path)
    p.add_argument("--source", type=Path, default=ROOT)
    args = p.parse_args()
    out = args.destination
    out.mkdir(parents=True, exist_ok=False)
    shutil.copyfile(args.source/"CMakeLists.txt", out/"CMakeLists.txt")
    for name in ("src", "include"):
        shutil.copytree(args.source/name, out/name)
    shutil.copyfile(HERE/"probe.hpp", out/"src/probe.hpp")
    for filename, edits in EDITS.items():
        path = out/"src"/filename
        source = path.read_text(encoding="utf-8")
        for anchor, replacement in edits:
            if source.count(anchor) != 1:
                raise RuntimeError(f"Update timing anchor in {filename}: {anchor}")
            source = source.replace(anchor, replacement)
        path.write_text('#include "probe.hpp"\n'+source, encoding="utf-8")


if __name__ == "__main__":
    main()
