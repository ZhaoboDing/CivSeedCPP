# CivSeedCPP

**English** · [简体中文](README.zh-CN.md) · [Validation](VALIDATION.en.md) · [MIT license](LICENSE)

Generate the opening map for **Civilization VI: Gathering Storm** from a map seed and a game seed, or search for starts next to Paititi. CivSeedCPP is a standalone C++20 command-line tool and static library for the **Tiny Lakes** map. It produces JSON maps and CSV search results. It runs without a game installation, game DLLs, Lua, Python or a database.

The original Python project, **[bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout)**, provided the reference for player selection, the map generation pipeline and the MapDump tools used for tile-by-tile comparisons. Thank you to bingyang1132 for making that work available under MIT.

## Quick start

[Windows x64 ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.6.1/CivSeedCPP-0.6.1-win64.zip) · [SHA-256](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.6.1/SHA256SUMS.txt) · [Build from source](#build-from-source)

Extract the v0.6.1 ZIP and open PowerShell in the directory containing `civseed.exe`. Try a short search on map 1223. This checks game seeds 0 through 13 for a Victoria start adjacent to Paititi, with at least two horse tiles next to the wonder.

```powershell
.\civseed.exe scan-games 1223 --game-seed 0 --count 14 --leader victoria --threads 4 --max-distance 1 --min-horses 2
```

```csv
map_seed,game_seed,leader,start,x,y,distance,horses,iron
1223,5,victoria,1907,47,31,1,2,0
```

The only match is **game seed 5**, starting at **(47, 31)**. To play it, enter both seeds in Advanced Setup and pick Victoria (Age of Steam). Leave the other leaders and city-states random. Match the settings below, especially **New** world age, **Abundant** resources and **Legendary** starts.

## Supported setup

| Setting | Value |
| --- | --- |
| Ruleset and map | Gathering Storm, Lakes, Tiny, 60 × 38, horizontal wrap |
| First turn | Ancient Era, Prince, Standard speed, disaster intensity 2 in the live tests |
| Roster | 4 major civilizations, 6 active city-states, no duplicate leaders or civilizations |
| Selection pools | All enabled, 50 civilizations, 76 leaders and 48 city-states in the reference `zh_Hans_CN` order |
| Other settings | Barbarians and tribal villages enabled, optional game modes off by default |

All **34,200 tiles and 150 starts** in 15 first-turn captures matched the generator. Thirteen captures include coastal lowland levels. The two oldest lack that field. Other map scripts and sizes are outside this release. A different language, DLC set or mod may change the selection order or rules. See [the tested configurations](VALIDATION.en.md).

## Generate maps and rosters

```powershell
.\civseed.exe lakes 1841189609 --game-seed 1841189608 --out random.json
.\civseed.exe lakes 490900610 --game-seed 490900609 --mode secret-societies --out secret.json
.\civseed.exe lakes 1223 --game-seed 5 --leader victoria --out victoria.json
.\civseed.exe players 5 --leader victoria
```

`lakes` takes the map seed. The game seed defaults to 0. Both accept integers from −2147483648 through 4294967295, with negative inputs interpreted as 32-bit unsigned values. Keep both seeds when sharing a result. The game seed affects the roster, start biases, resource adjustments and villages.

Omit `--leader` for four random leaders. Use `victoria`, `lincoln` or an [exact `LEADER_*` key](src/player_data.inc) to fix player 0. The other three leaders and six city-states are still drawn from the game seed. `players` takes a game seed directly. Add `--count N` to emit one JSON record per consecutive game seed.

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

`lakes`, `scan` and `scan-games` accept these options. **Bold** values are defaults. Random choices consume a draw at the corresponding stage, so replacing `4` with the observed value can change the rest of the map.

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

## Search for Paititi

```powershell
.\civseed.exe scan 0 --count 10000 --leader victoria --threads 8 --max-distance 4 --min-horses 1 --min-iron 1 --out hits.csv
```

* `scan` varies the map seed and holds the game seed fixed. It discards maps without Paititi immediately after wonder placement. It finishes the remaining maps before counting resources so start bonuses are included.
* `scan-games` holds the map seed fixed and varies the game seed. It reuses the map and random state after initial resource placement. Each branch draws the players, assigns starts, adjusts resources and places villages independently.

Both commands only return maps containing **Paititi**. `--max-distance` measures hex steps from player 0 to the nearest wonder tile. `--min-horses` and `--min-iron` count distinct neighboring tiles across the whole wonder. Omit a filter to leave it unrestricted. Results stream in seed order, with 1 to 256 workers and a default of one.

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

The `PlayerSetup` overload of `World::generate` accepts a trace pointer, `ResourceSet` and `MapOptions` after the stage. Use `ResourceSet::secret_societies` for Ley Lines and `MapOptions::apocalypse` for Apocalypse. The [search API](include/civseed/scan.hpp) uses `Search::resource_set` and `Search::options`. Workers run on the CPU. SIMD and GPU backends are not implemented.

## Build from source

Use CMake 3.20+ and a C++20 compiler. From the repository root on Windows x64, the optional first line downloads pinned CMake, Ninja and LLVM-MinGW archives, verifies their SHA-256 digests and extracts them under `.tools`. It updates PATH for the current PowerShell session only. Skip it if the tools are already installed.

```powershell
. .\tools\bootstrap-win64.ps1
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

For Visual Studio 2022 with the C++ workload, use a separate build directory.

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure
.\build-msvc\Release\civseed.exe --help
```

CTest runs offline, including the 15 in-game MapDump digests. Pass `-DBUILD_TESTING=OFF` at configure time to build only the library and CLI. The optional Python comparison tools are separate from the build.

## Credits and license

Released under the [MIT License](LICENSE), retaining the copyright notice of [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout). Development comparisons used a locally modified checkout of that Python project. No game installation files, databases, saves or raw captures are distributed.

This is an unofficial community project with no affiliation with or endorsement by Firaxis Games, 2K or Take-Two Interactive. See [third-party notices](THIRD_PARTY_NOTICES.md).
