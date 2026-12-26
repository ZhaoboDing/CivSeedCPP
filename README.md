# CivSeedCPP

**English** · [简体中文](README.zh-CN.md) · [Validation](VALIDATION.en.md) · [MIT license](LICENSE)

Generate a first-turn **Civilization VI: Gathering Storm** map from a map seed and a game seed, or search for starts next to Paititi. Choose a leader, player and city-state counts, and modes including Secret Societies. The standalone C++20 CLI and static library produce JSON maps with resources, coastal lowlands and starting plots, or CSV search results. They run without a game installation, game DLLs, Lua, Python or a database.

| v0.9.0 | Coverage |
| --- | --- |
| Generation and search | **18 scripts, 103 map and size combinations**, including Tiny-only Mirror |
| Batch search | Multi-threaded CPU or DirectCompute through natural wonder placement, staged filters and map reuse across game seeds |
| [GPU benchmarks](benchmarks/MATRIX.md) | `scan --backend auto` selected a backend for all 103 profiles. A separate 26,471-map comparison matched the CPU through 14 stages. |
| [Validation](VALIDATION.en.md) | 104 first-turn game captures passed across all 103 profiles. Another 130 offline Python comparisons passed. |

The original Python project, **[bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout)**, provided the reference for player selection, the map generation pipeline and the MapDump tools used for tile-by-tile comparisons. Thank you to bingyang1132 for making that work available under MIT.

## How fast is seed search?

### CPU search on main

On a Ryzen 7 7800X3D with 16 threads, CivSeedCPP scanned 4,096 Standard Lakes map seeds in **0.650 s** with one game seed per map and **0.665 s** with 32. Except for the unfiltered run, each search required Victoria (Age of Steam) next to Paititi with at least three horse tiles adjacent to the wonder. Times are medians of five runs including startup and CSV output.

| Standard map | Search | CivSeedCPP [77563b6](https://github.com/ZhaoboDing/CivSeedCPP/tree/77563b6a2b9cfee021455a6c0e472dbac2fcc3d6) | [Civ6SeedLab-CPP](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1) | Relative throughput |
|---|---:|---:|---:|---:|
| Lakes | All starts | 1.0665 s | 1.4574 s | 1.37× |
| Lakes | 1 game per map | 0.6499 s | 0.8083 s | 1.24× |
| Lakes | 32 games per map | 0.6649 s | 2.5474 s | 3.83× |
| Lakes | 4,096 games on one map | 0.2205 s | 0.4243 s | 1.92× |
| Continents | 1 game per map | 0.7752 s | 1.0060 s | 1.30× |
| Continents | 32 games per map | 0.7951 s | 2.0039 s | 2.52× |

Most maps failed the filter before the game seed changed, which kept the 32-game Lakes search close to the single-game time. Both Continents searches returned zero matches. All six CivSeedCPP searches produced byte-identical CSVs before and after optimization. In the unfiltered Lakes run, the two projects differed on 28 of 4,096 starting coordinates, as they did before the changes. [Detailed timings and parity checks](benchmarks/CPU-GEO.md) · [Reproduction steps](benchmarks/CPU-REPRO.md)

[Build from source](#build-from-source) and pass `--backend cpu` to use these optimizations. The v0.9.0 downloads below predate all three rounds.

### Earlier comparison with Seed Scout

On a Ryzen 7 7800X3D, searching the same 64 Standard Lakes seed pairs took **20.72 s** with the original Seed Scout generator (C extension enabled) and **45.07 ms** with CivSeedCPP for a Paititi start with at least three horses and five horse or iron tiles in total. That is **460×** on this sample. Both small batches used CPU. On a separate 4,096-map × 32-game search, an RTX 3070 added **1.73×** over C++ CPU alone.

[Compare 11 searches, raw timings, reproduction steps and the live Continents recheck](benchmarks/SCOUT.md). This benchmark predates the CPU optimizations above. Paired search requires a newer build than the v0.9.0 downloads below.

## Windows x64 downloads

[GPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe) · [CPU-only EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe) · [GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip) · [CPU-only ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip) · [SHA-256](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt) · [Release notes](RELEASE_NOTES.md)

On Windows x64, run either standalone EXE or extract one ZIP. GPU acceleration requires Direct3D 11 feature level 11_0. The CPU-only build has no Direct3D dependency. Both ZIPs contain `civseed.exe`. If you download a standalone EXE, substitute `civseed-gpu.exe` or `civseed-cpu.exe` in the examples.

Extract the Windows x64 ZIP and open PowerShell in the folder containing `civseed.exe`. Run `.\civseed.exe --version` to confirm `CivSeedCPP 0.9.0`. The commands `generate`, `scan` and `scan-games` share map options and default to `--map lakes --size tiny`.

```powershell
.\civseed.exe generate 12345 --game-seed 12344 --map continents --size standard --mode secret-societies --out continents.json
.\civseed.exe generate 77923 --game-seed 77922 --map archipelago --size small --players 5 --city-states 8 --leader LEADER_ALEXANDER --until resources --out islands.json
.\civseed.exe scan 12340 --count 14 --map continents --size small --game-seed 12344 --mode secret-societies --threads 2
```

## Maps and sizes

All six sizes are available for these 17 Gathering Storm scripts. The [registry](include/civseed/profile.hpp) also accepts exact file names such as `Continents_Islands.lua`. These names select compiled C++ implementations. Inland Sea and Tilted Axis have no horizontal wrap.

`lakes` · `continents` · `pangaea` · `continents-islands` · `seven-seas` · `highlands` · `archipelago` · `inland-sea` · `fractal` · `island-plates` · `primordial` · `small-continents` · `splintered-fractal` · `terra` · `tilted-axis` · `wetlands` · `shuffle`

| Size | Width × height | Default players / city-states | Maximum players / city-states |
|---|---:|---:|---:|
| `duel` | 44 × 26 | 2 / 3 | 4 / 6 |
| `tiny` | 60 × 38 | 4 / 6 | 6 / 10 |
| `small` | 74 × 46 | 6 / 9 | 10 / 14 |
| `standard` | 84 × 54 | 8 / 12 | 14 / 18 |
| `large` | 96 × 60 | 10 / 15 | 16 / 22 |
| `huge` | 106 × 66 | 12 / 18 | 20 / 24 |

`--players` includes player 0 and requires at least two players. `--city-states 0` disables city-states. The `players` command accepts the same size and count options. The additional multiplayer map `--map mirror` supports Tiny with 2–4 players and 0–6 city-states. Choose mirrored starts with `--start 1` (CLI default for Mirror) or standard starts with `--start 2`.

With Secret Societies, random leaders and default player counts, all 27 fields matched on [414,600 tiles and 1,805 starts](VALIDATION.en.md). We checked one seed pair per ordinary profile and two for Mirror. Fixed world maps, true starts, scenarios and third-party mods are outside this procedural set.

## Quick start

[GPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe) · [CPU-only EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe) · [GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip) · [CPU-only ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip) · [SHA-256](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt) · [Build from source](#build-from-source)

Extract the v0.9.0 ZIP and open PowerShell in the directory containing `civseed.exe`. Try a short search on map 1223. This checks game seeds 0 through 13 for a Victoria start adjacent to Paititi, with at least two horse tiles next to the wonder.

```powershell
.\civseed.exe scan-games 1223 --game-seed 0 --count 14 --leader victoria --threads 4 --max-distance 1 --min-horses 2
```

```csv
map_seed,game_seed,leader,start,x,y,distance,horses,iron
1223,5,victoria,1907,47,31,1,2,0
```

The only match is **game seed 5**, starting at **(47, 31)**. To play it, enter both seeds in Advanced Setup and pick Victoria (Age of Steam). Leave the other leaders and city-states random. Match the settings below, especially **New** world age, **Abundant** resources and **Legendary** starts.

## Settings for the Tiny Lakes example

| Setting | Value |
| --- | --- |
| Ruleset and map | Gathering Storm, Lakes, Tiny, 60 × 38, horizontal wrap |
| First turn | Ancient Era, Prince, Standard speed, disaster intensity 2 in the live tests |
| Roster | 4 major civilizations, 6 active city-states, no duplicate leaders or civilizations |
| Selection pools | All enabled, 50 civilizations, 76 leaders and 48 city-states in the reference `zh_Hans_CN` order |
| Other settings | Barbarians and tribal villages enabled, optional game modes off by default |

All **34,200 tiles and 150 starts** in 15 first-turn captures matched the generator. Thirteen captures include coastal lowland levels. The two oldest lack that field. Those captures cover Tiny Lakes in v0.6.1. A different language, DLC set or mod may change the selection order or rules. See [the tested configurations](VALIDATION.en.md).

## Generate maps and rosters

```powershell
.\civseed.exe lakes 1841189609 --game-seed 1841189608 --out random.json
.\civseed.exe lakes 490900610 --game-seed 490900609 --mode secret-societies --out secret.json
.\civseed.exe lakes 1223 --game-seed 5 --leader victoria --out victoria.json
.\civseed.exe players 5 --leader victoria
```

`lakes` takes the map seed. The game seed defaults to 0. Both accept integers from −2147483648 through 4294967295, with negative inputs interpreted as 32-bit unsigned values. Keep both seeds when sharing a result. The game seed affects the roster, start biases, resource adjustments and villages.

On Tiny with default counts, omit `--leader` for four random leaders. Use `victoria`, `lincoln` or an [exact `LEADER_*` key](src/player_data.inc) to fix player 0. The other three leaders and six city-states are still drawn from the game seed. `players` takes a game seed directly. Add `--count N` to emit one JSON record per consecutive game seed.

Use `--out` with a new filename or omit it to write to standard output. For a Ninja build, replace `.\civseed.exe` in examples with `.\build\civseed.exe`.

### Map options and modes

The following first-turn capture used Alexander, Balanced starts and Secret Societies. The last command prints `0,430`, meaning player 0 starts on tile 430.

```powershell
.\civseed.exe lakes 120 --game-seed 119 --leader LEADER_ALEXANDER --mode secret-societies --world-age 3 --resources 3 --start 1 --temperature 2 --rainfall 1 --sea-level 2 --detail mapdump --out alexander.json
$map = Get-Content -Raw .\alexander.json | ConvertFrom-Json
$map.starts[0] -join ','
```

For a second verified example, choose Ambiorix with Dramatic Ages and Zombie Defense. All five randomizable map settings are random here.

```powershell
.\civseed.exe lakes 52884706 --game-seed 52884705 --leader LEADER_AMBIORIX --mode "dramatic-ages,zombies" --world-age 4 --resources 4 --start 1 --temperature 4 --rainfall 4 --sea-level 4 --detail mapdump --out gaul.json
```

`generate`, `lakes`, `scan` and `scan-games` accept these options. **Bold** values are defaults. See the Mirror exception for `--start` above. Random choices consume a draw at the corresponding stage, so replacing `4` with the observed value can change the rest of the map.

| Option | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| `--world-age` | **New** | Standard | Old | Random |
| `--temperature` | Hot | **Standard** | Cold | Random |
| `--rainfall` | Arid | **Standard** | Wet | Random |
| `--sea-level` | Low | **Standard** | High | Random |
| `--resources` | Sparse | Standard | **Abundant** | Random |
| `--start` | Balanced | Standard | **Legendary** | Unavailable |

`--mode` defaults to `standard`. Combine modes with commas inside quotes. `secret-societies` enables Ley Lines and `apocalypse` changes volcano placement. The tested combinations with `zombies`, `dramatic-ages` and `heroes` required no further first-turn changes. Later gameplay events and untested combinations are outside the validation scope.

For older tests, `--resource-set standard` or `--resource-set ley-lines` is an alternative to `--mode`. The v0.2 fixture uses `--roster fixed --resource-set ley-lines` with Lincoln or Victoria, three preset opponents and six preset city-states. It skips the roster draws.

## Batch search

Both builds default to CPU. The GPU build supports automatic selection with `--backend auto`.

```powershell
.\civseed.exe scan 100000 --count 12288 --map lakes --size tiny --threads 16 --backend auto --batch-size 256 --mode secret-societies --stats
.\civseed.exe scan 100000 --count 1000 --map continents --size standard --wonder none --min-land 1200 --min-river-tiles 80 --min-resource 42=5 --min-resource 43=3 --threads 16 --stats
```

* The default backend is `cpu`. Native Windows DirectCompute builds support `scan --backend terrain` for all 103 supported script and size combinations. The 17 random map scripts have six sizes each. Mirror requires Tiny with `--start 1` or `--start 2`. The GPU handles fractals, landmass retries, island layers, ridges, climate, shallow-water expansion, mirroring and terrain filters. Only survivors return tile data. The CPU restores area information and continues through resources and starts. See [coverage and timings](benchmarks/TERRAIN.md).
* `--backend gpu` uses that path for map-seed scans where available. Fixed-map scans and builds with only the ridge shader use the final ridge pass or pair. Use `--backend ridges` to force that implementation. Explicit GPU modes fail on device errors.
* For longer scans use `--backend auto --batch-size 256 --stats`. The native Windows GPU build uses [timings for all 103 profiles](benchmarks/MATRIX.md) to select a backend for 4,096 or more map seeds with batches of 256–512. Most use `device` through wonder placement. Several small profiles use `terrain` or CPU for multi-threaded wonder searches. This is a fixed policy calibrated on a Ryzen 7 7800X3D and RTX 3070. Check `device_maps`, `terrain_maps` and `gpu_maps` for actual coverage.
* Fixed-map rerolls, scans below 4,096 inputs and batches below 128 stay on CPU in auto mode. Batches of 128–255 retain the [earlier terrain and ridge thresholds](benchmarks/TERRAIN.md). Batch size defaults to 256 and accepts 1–512. Auto reports GPU setup, submission or readback failures and resumes on CPU from the first unfinished seed. See [recovery tests](benchmarks/RECOVERY.md).
* `--wonder` accepts `paititi` (default), a natural wonder feature ID (6–29 or 36–45), or `none`. With `none`, distance is −1, neighboring horse and iron counts are zero, and wonder-specific thresholds are unavailable.
* Combine `--min-land` at base terrain, `--min-river-tiles` at rivers and repeatable `--min-resource ID=COUNT` for map-wide resource tile counts after start adjustments. All conditions must pass. Add `--stats` for input, match, GPU map and rejection counts on stderr.
* [Search::filters](include/civseed/scan.hpp) accepts thread-safe read-only predicates for any of the 14 stages. Call `scan_seeds` to get ordered hits and rejection counts. Rerolls reuse the resource stage or the first earlier predicate stage. See the [API example](benchmarks/BATCH.md) and [asynchronous pipeline tests](benchmarks/PIPELINE.md).

The scanner tests natural wonder eligibility once per tile and retains the original placement order. Fixed-map searches sharing a resource checkpoint cache the major region plan and its post-selection resource and RNG state separately for land and ocean starts. Leader biases and city-state starts still run per game. GPU scans overlap dispatch with CPU work on the adjacent batches. At most two batches of unfinished maps are held in memory. Reduce `--batch-size` on memory-constrained systems.

### GPU terrain filters

These commands use the GPU build. For the CPU-only build, replace `--backend terrain` with `--backend cpu`.

```powershell
.\civseed.exe scan 100000 --count 4096 --map shuffle --size standard --mode secret-societies --min-land 907 --min-hills 181 --min-mountains 22 --min-terrain 4=45 --backend terrain --threads 16 --stats
.\civseed.exe scan 100000 --count 8192 --map lakes --size tiny --mode secret-societies --min-land 1995 --backend terrain --threads 16 --stats
.\civseed.exe scan 100000 --count 4096 --map continents --size standard --mode secret-societies --min-land 1587 --min-hills 317 --min-mountains 58 --min-terrain 15=635 --min-terrain 4=86 --backend terrain --threads 16 --stats
```

All terrain minima apply together at `base`, before volcanoes and wonder placement. The Continents command requires at least 1,587 land tiles, 317 hills, 58 mountains, 635 coast tiles and 86 plains hills. A plains hill contributes to all applicable counts. Repeat `--min-terrain ID=COUNT` for any of the 17 terrain IDs (0–16). Repeating an ID keeps the largest minimum. The same filters work on the CPU, including `scan-games`.

`terrain_maps` counts inputs to the GPU terrain path. `gpu_rejected` counts early rejections. `upload_bytes` and `readback_bytes` measure batch payloads, excluding initialization. If a custom `plots` callback must see all maps before terrain filtering, the host applies the thresholds after that callback.

### Experimental GPU river and wonder filters

Native Windows builds with DirectCompute support three `scan` modes for river and candidate filtering. Each starts with `terrain`. Use `rivers` to generate river paths and check the minimum number of river tiles on the GPU. Use `candidates` to compute ordered candidate lists for all 34 wonder rules and reject maps with no candidate for the requested wonder. Use `pipeline` to enable both. Mirror uses GPU rivers with `pipeline` and checks its four center positions on the CPU. It does not support `candidates` alone.

```powershell
.\civseed.exe scan 100000 --count 4096 --map continents --size standard --mode secret-societies --min-river-tiles 430 --wonder 20 --backend pipeline --threads 16 --stats
```

A candidate is only a possible location. With these three modes the CPU still places wonders, checks the final map, generates resources and evaluates starts. A custom `wonders` callback disables candidate rejection so the callback sees the placed map. `river_maps` and `candidate_maps` count maps submitted to each stage. `river_rejected` and `candidate_rejected` count device decisions already included in the stage totals. `post_upload` and `post_readback` give additional transfer sizes in bytes.

The CPU reuses continent boundaries and marks volcano exclusion zones as it places them. In `pipeline`, two terrain buffers alternate on the GPU. The river and wonder stages reuse resident tiles and exchange compact edits with the CPU. Large batches overlap CPU work on one half with GPU work on the other. The new modes remain opt-in. See [measurements for the first three modes](benchmarks/ASYNC.md). For CPU-only builds, replace `pipeline` with `cpu`. The same thresholds work with `scan-games` on the CPU.

### Keep rivers through wonder placement on the GPU

`scan --backend resident` supports all 103 map and size combinations, including Tiny Mirror. After CPU continent and volcano generation, the GPU computes rivers, lakes, floodplains, ice, vegetation, reefs and final natural wonder placement without a host round trip between these stages. For wonder searches, maps missing the requested wonder can be discarded before transferring any tile edits. The CPU restores survivors, updates areas and cliffs, and continues through resources and starting positions.

```powershell
.\civseed.exe scan 100000 --map lakes --size tiny --mode secret-societies --count 4096 --threads 16 --backend resident --batch-size 256 --stats
```

`feature_maps` counts maps reaching lake and feature generation. `placement_maps` counts maps reaching final placement. `placement_rejected` counts maps that had candidates but did not place the requested wonder. These rejections already contribute to `rejected_wonders`. Custom stage callbacks from rivers through wonders disable early wonder rejection to preserve callback order. This backend is opt-in. On the test PC, it led all nine four-thread queries and both 16-thread Lakes queries. For the other 16-thread queries, `terrain` was fastest. See [validation and scan performance](benchmarks/PLACEMENT.md).

### Generate continents and volcanoes on the GPU

With `scan --backend device`, terrain, continents, volcanoes, rivers, lakes, features and natural wonder placement share GPU buffers on all 103 profiles. Only surviving maps return tile data. The CPU resolves options, handles retry windows and restores detailed checkpoints including cliffs before continuing through resources and starts. A GPU-enabled build is required. The CPU-only build needs no GPU runtime. See [performance and recovery tests](benchmarks/RECOVERY.md).

```powershell
.\civseed.exe scan 100000 --map continents --size standard --count 4096 --threads 16 --batch-size 256 --mode secret-societies --min-river-tiles 430 --wonder 20 --backend device --stats
```

Use `post_upload=0` to check for intermediate uploads. Compare `readback_bytes + post_readback` for the same query across backends. Queries that keep most maps can transfer more bytes because the CPU needs both the original terrain and subsequent edits. On a Ryzen 7 7800X3D and RTX 3070 the parallel continent and volcano kernels put `device` ahead of `resident` by 5–43% in nine 16-thread scans. See [initial GPU stage timings](benchmarks/GPU-STAGES.md) and [the original data flow](benchmarks/DEVICE.md). Set `CIVSEED_GPU_TIMING=1` for cumulative GPU microseconds per stage.

### Two-level search and region filters (development build)

Build from the current sources for these options. The v0.9.0 downloads can reproduce individual maps with `scan-games`.

```powershell
.\civseed.exe scan 0 --count 1000000 --game-seed 0 --games 128 --leader victoria --map lakes --size tiny --world-age 1 --resources 3 --start 3 --max-distance 1 --region wonder:1:resource:42=5 --backend auto --threads 16 --stats
```

`--count` counts maps. `--games` counts consecutive game seeds per map and defaults to one. This example looks for Victoria (Age of Steam) starting beside Paititi with at least five distinct horse tiles adjacent to the wonder. Map seed **760219** and game seed **1** match. CSV rows are ordered by map seed, then game seed.

Repeat `--region anchor:radius:layer:id=minimum` to require multiple conditions together. Use `wonder` for the entire target footprint or `start` for player 0. Hex rings 1 through radius exclude anchor tiles and count overlapping plots once. Layers are `resource`, `terrain` and `feature`. For example, `--region start:2:terrain:0=3` requires three flat grassland tiles within two rings. Horses and iron use IDs 42 and 43. The example is equivalent to `--min-horses 5`.

The GPU checks potential sites. The CPU checks resources and possible major starts, including strategic additions from Legendary or Balanced starts. The final check uses the adjusted resource grid. Use `--no-prune` to disable regional bounds for comparison. See [rules and benchmarks](benchmarks/REGIONS.md).

### Search for Paititi

```powershell
.\civseed.exe scan 0 --count 10000 --leader victoria --threads 8 --max-distance 4 --min-horses 1 --min-iron 1 --out hits.csv
```

* `scan` varies the map seed and holds the game seed fixed by default. It discards maps without Paititi immediately after wonder placement. It counts resources after start bonuses are applied.
* `scan-games` holds the map seed fixed and varies the game seed. It reuses the map and random state after initial resource placement. Each branch draws the players, assigns starts, and adjusts resources independently.

Both commands default to **Paititi**. `--max-distance` measures hex steps from player 0 to the nearest wonder tile. `--min-horses` and `--min-iron` count distinct neighboring tiles across the whole wonder. Omit a filter to leave it unrestricted. Results stream in seed order, with 1 to 256 workers and a default of one.

On the [quick start](#quick-start) search, adding `--mode secret-societies --min-iron 1` yields game seeds 0, 2, 9 and 12.

## Read the JSON

Tile indices start at zero. Use `i = 60*y + x`. North is increasing `y`, so render row 37 first for a north-up map.

| Field | Interpretation |
| --- | --- |
| `terrain`, `plots` | Final terrain and initial plot class. Grassland, plains, desert, tundra and snow start at 0, 3, 6, 9 and 12. Add 1 for hills or 2 for mountains. Coast is 15 and ocean is 16. |
| `area`, `continent`, `feature` | Area and continent IDs, plus features including natural wonders. Paititi is 45. |
| `coastal_lowland` | −1 for other tiles, 0 through 2 for lowland levels. |
| `river_w`, `river_nw`, `river_ne` | Edge flags. Append `_flow` for directions. The same three suffixes on `cliff` indicate cliffs. |
| `resource`, `resource_count`, `improvement` | Resource ID, quantity and improvement ID. Horses are 42, iron 43, Ley Lines 54 and tribal villages 9. Absent features, resources and improvements use −1. |
| `mode`, `resource_set` | Selected modes and resource table. `standard` has 54 entries and `ley-lines` has 55. |
| `majors`, `minors`, `ids`, `starts` | Civilizations, leaders, player IDs and sorted `[player_id, tile_index]` pairs. Inactive `hidden_city_state_slots` have no starts. |
| `calls`, `next_state`, `game_calls`, `game_state` | Draw counts and states of the map and game streams. A random roster consumes 104 game draws, or 102 with a named leader. |

### Inspect a stage

```powershell
.\civseed.exe lakes 1223 --leader victoria --until resources --out before.json
.\civseed.exe lakes 1223 --leader victoria --trace draws.tsv --out after.json
.\civseed.exe lakes-prefix 2040225286 --out prefix.json
```

The stages in order are `plots`, `base`, `continents`, `volcanoes`, `rivers`, `lakes`, `features`, `cliffs`, `wonders`, `fissures`, `lowlands`, `resources`, `starts` and `goodies` (default). `--trace` writes the stream, draw number, stage, label, original and effective bounds, result and resulting state to a TSV file. `lakes-prefix` exports just the first five height fields as `heights[layer][y][x]`.

Use `--detail mapdump` on a finished map to add river crossings, passability, fertility and terrain flags. This leaves the random streams unchanged. See [validation](VALIDATION.en.md) for direct comparisons with game captures.

## Use the C++ library

Save this as `example.cpp`. The output is `5 1907` followed by `1222 1555`.

```cpp
#include <civseed/world.hpp>
#include <iostream>

int main() {
    civseed::PlayerSetup setup{"victoria"};
    auto saved = civseed::World::generate(1223, 5, setup, "resources");
    for (auto seed : {5u, 1222u}) {
        auto branch = saved;
        branch.reroll(seed, setup);
        branch.run_until();
        std::cout << seed << " " << branch.starts[0] << '\n';
    }
}
```

With this repository in a `CivSeedCPP` subdirectory, add the following to your CMake project.

```cmake
add_subdirectory(CivSeedCPP)
add_executable(example example.cpp)
target_link_libraries(example PRIVATE civseed)
if(MINGW)
    target_link_options(example PRIVATE -static)
endif()
```

[World](include/civseed/world.hpp) exposes `advance()` for a single stage and `run_until()` for a target stage. Copy a checkpoint before starts and call `reroll()` to change the game seed and roster without advancing the map stream. Each copy owns its grids and random states. Trace pointers are caller-owned, so disable tracing or give each worker its own tracer.

The `PlayerSetup` overload of `World::generate` accepts a trace pointer, `ResourceSet` and `MapOptions` after the stage. Use `ResourceSet::secret_societies` for Ley Lines and `MapOptions::apocalypse` for Apocalypse. The [search API](include/civseed/scan.hpp) uses `Search::resource_set` and `Search::options`. Use `Search::min_land`, `min_hills`, `min_mountains` and `min_terrain[id]` to filter base terrain on the selected backend.

## Build from source

Use CMake 3.20+ and a C++20 compiler. From the repository root on Windows x64, the optional first line downloads pinned CMake, Ninja and LLVM-MinGW archives, verifies their SHA-256 digests and extracts them under `.tools`. It updates PATH for the current PowerShell session only. Skip it if the tools are already installed.

```powershell
. .\tools\bootstrap-win64.ps1
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DCIVSEED_D3D11=OFF` at configure time for a CPU-only build. For native Windows hardware comparisons, use `-DCIVSEED_D3D11=ON -DCIVSEED_TEST_GPU=ON`.

On x64, the build detects AVX2 at runtime for fractal refinement, ridges, continent borders and long shuffles. Older CPUs use the scalar implementation. Use `-DCIVSEED_AVX2=OFF` to disable SIMD kernels. Tracing keeps fractal refinement and ridges scalar. See the [latest CPU timings for continent assignment, lakes and lowlands](benchmarks/CPU-GEO.md). Earlier comparisons cover [full scans](benchmarks/CPU-HOT.md) and [ridges and continent selection](benchmarks/CPU-RIDGES.md).

For Visual Studio 2022 with the C++ workload, use a separate build directory.

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure
.\build-msvc\Release\civseed.exe --help
```

CTest runs offline, including 104 new and 15 earlier in-game MapDump digests. Pass `-DBUILD_TESTING=OFF` at configure time to build only the library and CLI. The optional Python comparison tools are separate from the build.

## Credits and license

Released under the [MIT License](LICENSE), retaining the copyright notice of [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout). Development comparisons used a locally modified checkout of that Python project. No game installation files, databases, saves or raw captures are distributed.

Thanks to legengen for the ridge, continent and neighbor lookup techniques in [Civ6SeedLab-CPP](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1). See [third-party notices](THIRD_PARTY_NOTICES.md#civ6seedlab-cpp) for source files and attribution.

This is an unofficial community project with no affiliation with or endorsement by Firaxis Games, 2K or Take-Two Interactive.
