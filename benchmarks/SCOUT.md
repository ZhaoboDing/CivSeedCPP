# How much faster is seed search than Civ6 Seed Scout?

[简体中文](SCOUT.zh-CN.md) · [Project](../README.md) · [Original project](https://github.com/bingyang1132/civ6-seed-scout)

On the same 64 Standard Lakes seed pairs, CivSeedCPP was **306× as fast** listing all starts and **460× as fast** searching for a resource-rich Paititi start. On eight maps with eight game seeds each, it was **824× as fast** on this sample. All three small batches ran on the CPU. On a separate 4,096-map × 32-game search, GPU acceleration gave **1.73×** the throughput of the C++ CPU backend.

The biggest savings come from skipping work. A new game seed can move the start or add a horse. It cannot put Paititi on a map that lacks it.

## Matched seed pairs

Victoria (Age of Steam), Secret Societies enabled, Apocalypse and other extra modes off. **Adjacent + strategic resources** means the start borders Paititi and at least five distinct tiles touching the wonder contain horses or iron, including at least three horses. Count the union of the three wonder tiles’ outer rings after start adjustments. The timed scan filters distance and horses, then checks the combined count in the CSV reader.

Each row covers 64 pairs. Scout times are medians of three runs in seconds. C++ times are medians of nine runs in milliseconds. Ratios use unrounded times. Hits count pairs, so one map can contribute several hits.

| Map | Requirement | Maps × games | Hits | Scout (s) | C++ (ms) | Speedup |
|---|---|---:|---:|---:|---:|---:|
| Standard Lakes | All starts | 64 × 1 | 64 | 20.721 | 67.67 | 306.2× |
| Standard Lakes | ≥2 horses within 3 rings of start | 64 × 1 | 21 | 20.721 | 67.46 | 307.2× |
| Standard Lakes | Paititi present | 64 × 1 | 12 | 20.721 | 47.13 | 439.7× |
| Standard Lakes | Start next to Paititi | 64 × 1 | 3 | 20.721 | 45.44 | 456.0× |
| Standard Lakes | Adjacent + strategic resources | 64 × 1 | 1 | 20.721 | 45.07 | 459.7× |
| Tiny Lakes | All starts | 64 × 1 | 64 | 12.625 | 42.02 | 300.4× |
| Tiny Lakes | Adjacent + strategic resources | 64 × 1 | 0 | 12.625 | 28.62 | 441.1× |
| Standard Continents | All starts | 64 × 1 | 64 | 16.128 | 69.50 | 232.0× |
| Standard Continents | Paititi present | 64 × 1 | 11 | 16.128 | 55.86 | 288.7× |
| Standard Lakes · fixed | Adjacent + strategic resources | 1 × 64 | 23 | 20.022 | 29.95 | 668.5× |
| Standard Lakes · paired | Adjacent + strategic resources | 8 × 8 | 3 | 19.317 | 23.45 | 823.8× |

- Checking horses near the start requires assigning starts and adjusting resources. It costs about as much as listing every start.
- Only 12 of the 64 Standard Lakes maps had Paititi. The other 52 skipped resources and starts. Adding adjacency and the resource requirement left **345002 / 1**, with four horses and one iron.
- For 64 games on map 345002, initial resource placement runs once. In the 8 × 8 case, only eight pairs reached the inner search and three matched. A different seed range can change these savings substantially.

### Single map and first match

In separate [three-run latency tests](results/7800x3d-3070/scout/latency.csv), a full map for 345002 / 1 took **2.341 s** in Scout and **25.04 ms** including MapDump JSON output in C++ (**93×**). We also timed the 43 inputs from 344960 through the first hit at 345002. The same fixed prefix took **13.236 s** and **38.52 ms** (**344×**). The endpoint was known in advance. These times do not predict how long an arbitrary search will take.

## What does the GPU add?

Both columns use CivSeedCPP, with three runs per backend. Auto used the GPU for all 4,096 maps except in the fixed-map test. Rates count **map seeds/s**, except for the fixed map where they count **game seeds/s**. Speedup is CPU time divided by auto time.

| Map | Requirement | Maps × games | Hits | CPU/s | Auto/s | Auto (s) | Speedup |
|---|---|---:|---:|---:|---:|---:|---:|
| Standard Lakes | All starts | 4096 × 1 | 4096 | 1,384 | 1,813 | 2.260 | 1.31× |
| Standard Lakes | ≥750 base hills | 4096 × 1 | 0 | 6,129 | 7,217 | 0.568 | 1.18× |
| Standard Lakes | Paititi present | 4096 × 1 | 713 | 2,332 | 4,210 | 0.973 | 1.81× |
| Standard Lakes | Adjacent + strategic resources | 4096 × 1 | 1 | 2,567 | 4,452 | 0.920 | 1.73× |
| Tiny Lakes | Adjacent + strategic resources | 4096 × 1 | 0 | 4,388 | 5,806 | 0.705 | 1.32× |
| Standard Lakes · fixed | Adjacent + strategic resources | 1 × 4096 | 1443 | 7,584 | 7,350 | 0.557 | CPU / CPU |
| Standard Lakes · paired | Adjacent + strategic resources | 4096 × 32 | 11 | 2,498 | 4,327 | 0.947 | 1.73× |

The 4,096 × 32 run covered 131,072 pairs. Only **96** reached the inner game-seed search. All 11 hits were on map 345002. The measured rate was 4,327 map seeds/s, equivalent to covering about 138,000 pairs/s. Counting those as fully generated worlds or multiplying the GPU ratio by the small-batch 824× figure would overstate performance.

The hills test counts base hills before later edits such as volcanoes. All inputs failed, so this row only measures rejection cost. Both fixed-map runs used CPU.

## Correctness and limits

**320 of 320 comparisons passed** across 17 grid arrays and all starts. Some pairs recur in different batches. The previously divergent Standard Continents **344965 / 1** remains in the sample. A turn-one game capture confirmed plot 3375 for player 0. After the fix, all 27 fields on all 4,536 plots and all 20 starts agree with the game. See [live validation and root cause](../VALIDATION.en.md).

We reused the unchanged Scout generation baseline and CLI digests and reran matched, bulk and latency tests on the fixed C++ build. Any grid or start mismatch now stops the matched benchmark. Large batches cross-check ordered C++ hits between backends. We did not regenerate all 131,072 pairs with Scout. See [C++ grid digests](results/7800x3d-3070/scout/grids.csv).

## Method

- Windows x64, Ryzen 7 7800X3D, RTX 3070 8 GB, 16 workers. [Public Scout 0.4.5](https://github.com/bingyang1132/civ6-seed-scout/tree/12e695b3784d30837b60825b5d86ea436e604c5a), Python 3.12.10, NumPy 2.5.1, C extension enabled. The local fork with extra map reuse was excluded. [CivSeedCPP 8e0dd86](https://github.com/ZhaoboDing/CivSeedCPP/tree/8e0dd86244d9c09d4a6647b9d3480409302d5640), LLVM-MinGW Release, includes paired search from source.
- Upstream [roll.py](https://github.com/bingyang1132/civ6-seed-scout/blob/12e695b3784d30837b60825b5d86ea436e604c5a/seedscout/mapgen/roll.py) starts one process per pair. The baseline keeps player resolution, Session, the game DLL, Lua and the child process model. It returns only verification hashes, omitting scoring, UI, map saves and even external predicate evaluation. Rows sharing inputs reuse that generation baseline. Compound rules are evaluated externally. A separate unmodified CLI run including analysis and saves took 24.13 s for 64 Standard Lakes pairs.
- One C++ CLI process per batch, including startup, filtering, CSV parsing and final checks. Normal scans stop after starts and skip goody huts. Full correctness checks use `generate` separately. Timed batches ran sequentially. Speedups include architecture, process overhead and reuse. They do not isolate language speed. The Standard Lakes baseline ranged from 18.70 to 22.10 s. The corresponding C++ strategic-resource search took 41.9–53.0 ms.
- Gathering Storm, New world age, Abundant resources, Legendary starts, standard climate and sea level. Random opponents and city-states. Standard uses 8 players and 12 city-states, Tiny uses 4 and 6. Single-game scans use game seed 1. Standard begins at map 344960, Tiny at 760192. The fixed map is 345002. Paired scans start at map 344996. Game seeds start at 1 and increase by one. These ranges deliberately include a known hit and cannot estimate global rarity.

## Reproduce / 复现

[Driver / 对照脚本](scout_compare.py) · [Scout](results/7800x3d-3070/scout/scout.csv) · [roll.py](results/7800x3d-3070/scout/roll.csv) · [Matched / 同批](results/7800x3d-3070/scout/matched.csv) · [Bulk / 大批](results/7800x3d-3070/scout/bulk.csv)

Use a clean upstream checkout at [12e695b](https://github.com/bingyang1132/civ6-seed-scout/tree/12e695b3784d30837b60825b5d86ea436e604c5a). Follow its setup, build `_mgfast` with `seedscout\mapgen\cext\build.bat`, and configure a matching local game and database snapshot. For these tests the cached gameplay DB contains 55 resources including ley lines and the Chinese roster includes `LEADER_VICTORIA_ALT`. Keep the DB unchanged during the run. Use a new output directory. The `--roll` run writes local maps and paths. Keep those files private.

原版需要本机游戏和数据库。请使用上面链接的独立检出目录，按原项目说明安装依赖并编译 C 扩展。使用中文领袖池和含地脉的 55 种资源快照，确认有蒸汽时代维多利亚。可通过 `AUTOCIV_GAMEPLAY_DB` 和 `AUTOCIV_CONFIG_DB` 指向本机快照。复现时使用空输出目录，运行期间不要更换数据库。仅测试 C++ 大批量时，可跳过 Python 原版和同批对照步骤，直接运行带 `--large` 的命令。对照脚本使用 Python，C++ 生成器本身独立运行。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DCIVSEED_D3D11=ON
cmake --build build
$bench = "benchmarks/scout_compare.py"
$out = "build/comparison"
$scout = "../scout-upstream"
python $bench $out --scout $scout --repeats 3
python $bench $out --scout $scout --roll build/scout-maps
python $bench $out --cpp build/civseed.exe --reference build/scout-maps --repeats 9
python $bench $out --scout $scout --cpp build/civseed.exe --latency
python $bench $out --cpp build/civseed.exe --large 4096 --repeats 3
python $bench $out
```
