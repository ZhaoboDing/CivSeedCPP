# Validating CivSeedCPP

**English** · [简体中文及历次实验记录](VALIDATION.md) · [Usage](README.md)

Run the offline suite after [building the project](README.md#build-from-source).

```powershell
ctest --test-dir build --output-on-failure
ctest --test-dir build -R "^(live_profiles|mapdump)$" --output-on-failure
```

The first command runs the full suite. The second runs the two first-turn regression suites. Neither command needs the game or Python.

## CPU search regression checks

The [baseline](https://github.com/ZhaoboDing/CivSeedCPP/tree/3e7a7bf058db09b1146e67bb519e909474ace083) and the three rounds covering [ridges and centers](benchmarks/CPU-RIDGES.md), [full scans](benchmarks/CPU-HOT.md) and [continents, lakes and lowlands](benchmarks/CPU-GEO.md) each passed all 40 offline CPU tests in independent builds from Git archives.

- The final round matched [e26b28f](https://github.com/ZhaoboDing/CivSeedCPP/tree/e26b28f9afdb7970e28a87a81c6f693e8aedcb16) at all 14 stages on 9,840 maps (43,756,032 tiles) with AVX2 enabled and again with it disabled. Checks covered tile fields, areas, rivers, starts, and the states and draw counts of both random streams.
- A separate sample of 40 maps for each of 103 profiles matched across all 14 stages between [77563b6](https://github.com/ZhaoboDing/CivSeedCPP/tree/77563b6a2b9cfee021455a6c0e472dbac2fcc3d6) and the original [3e7a7bf](https://github.com/ZhaoboDing/CivSeedCPP/tree/3e7a7bf058db09b1146e67bb519e909474ace083) on all 4,120 maps. The DirectCompute build passed six targeted tests. Samples may overlap. These checks used existing captures.
- All six searches produced byte-identical CSVs across CivSeedCPP builds. Five filtered searches matched SeedLab on the selected fields. The unfiltered Lakes search retained 28 previously observed starting-coordinate differences against SeedLab. See [reproduction steps and scope](benchmarks/CPU-REPRO.md).

## Tiny Mirror -8 / -4

**The corrected generator matches all 27 fields on all 2,280 tiles in the turn-one capture.** This separate Gathering Storm game used Tiny Mirror (60 × 38), mirrored starts, Apocalypse and Secret Societies. All four players and six city-states were random. World age, resources, temperature, rainfall and sea level were set to Random. The roster, all ten starts and 42 inactive slots match. The map contains 297 resource tiles including 23 ley lines, 14 villages and 18/18/19 lowlands at levels 0/1/2.

The earlier six differences compared C++ with a Python reference that used the corrected continent count. Both missed an earlier continent assignment. Against the game, the old C++ build differed on 284 distinct tiles, including 252 resource types and all four major starts. The original six plots resolve as follows, using zero-based IDs.

| Plot | 803 | 985 | 1293 | 1355 | 1476 | 1537 |
| --- | --- | --- | --- | --- | --- | --- |
| Game and fixed build | Empty | Bananas | Empty | Sheep | Iron | Wheat |

1. After terrain reflection, continent assignment still uses the original lake mask. Three water tiles from (17, 29) to (17, 31) retain continent 30. Their reflections across the map have no continent. The old code excluded all water. Restoring just those three IDs before resource generation reproduced the game's resources, villages and starts. Resource placement groups plots by continent. Banana handling is unchanged.
2. [CPU generation](src/terrain.cpp) and [GPU batch restoration](src/batch.cpp) use the original lake mask with no extra transfer. Mirror 22 / 21 and 12345 / 12344 still match their captures. The [stage tests](tests/batch.cpp) also check the single-tile wonder on plot 1110 (feature 39), water on both sides and all ten starts.
3. The first command uses the local capture. The second runs the [in-game digest](tests/mapdump.cmake) and the existing matrix offline.

```powershell
python -B tests/check_mapdump.py Mirror_tiny_m-8_g-4 --direct-setup --digest --cli build/civseed.exe
ctest --test-dir build -R "^(mapdump|live_profiles)$" --output-on-failure
```

## Standard Continents 344965 / 1

**The turn-one MapDump confirmed plot 3375 (15, 40) for Victoria (Age of Steam).** The [Scout comparison](benchmarks/SCOUT.md) originally found plot 3515 in C++. The new capture used Gathering Storm, Standard Continents (84 × 54), Secret Societies only, eight players and twelve city-states with all remaining slots random. World age was New, resources Abundant, starts Legendary, and temperature, rainfall and sea level Standard.

The game agreed with Scout on all 17 shared arrays and 20 starts. Before the fix, 965 distinct tiles and 19 player starts differed from the game in C++. The fixed generator matches **all 4,536 tiles across 27 fields**, all 20 starts, the roster and 36 inactive slots. This includes 567 resource tiles (38 ley lines), 35 villages and 24/25/25 coastal lowlands at levels 0/1/2.

1. Scout and C++ agreed through cliffs. At wonder placement, the Fountain of Youth at (14, 37) left Everest's chosen center (17, 28) legal but blocked the remaining footprint. No Everest was placed. The standard placement path still flattened the center from grassland mountain to grassland. Custom layouts use a separate path.
2. At the end of placement both streams had 548,710 map draws. The first differing draw was 548,717 during the fissure shuffle. The missing flat tile reduced the bound from 153 to 152. The actual tile 2369 received a geothermal fissure. The downstream differences included 897 resource types and 61 improvements.
3. The CPU now resets the center on failed ordinary placement. GPU placement records a terrain-only edit, refreshes affected land masks and leaves the center available to filters. [Stage tests](tests/batch.cpp) compare all 14 checkpoints, including RNG states, and reject a false Everest hit. The [offline regression](tests/mapdump.cmake) uses the digest of the real capture. The first command below requires the local capture, the second runs offline.

```powershell
python -B tests/check_mapdump.py Continents_standard_m344965_g1 --leader victoria --direct-setup --digest --cli build/civseed.exe
ctest --test-dir build -R "^(mapdump|paired_search|paired_device)$" --output-on-failure
```

## First-turn checks across all procedural profiles

**104 games across 103 profiles matched on all 414,600 tiles and all 1,805 starts.** We launched new single-player games on Windows version 1.0.12.74 (1331792) and captured MapDump v3 before moving a unit. The [fixture list](tests/live_profiles.txt) contains the script, size, map seed and in-game digest for every test. The game seed is always one less than the map seed.

The matrix covers 17 scripts at six sizes each plus two Tiny Mirror seeds. We used Simplified Chinese, Ancient Era, Standard speed, Secret Societies alone, default counts, random leaders and city-states, and no duplicate civilizations or leaders. World age, resources, temperature, rainfall and sea level were 1, 3, 2, 2 and 2. Starts were Legendary (3) except on Mirror (mirrored, 1). Each ordinary profile has one seed pair. Other seeds and settings remain outside this sample.

| In-game checks | Matched |
| --- | ---: |
| 27 fields including terrain, areas, continents, features, river edges and flows, cliffs, lowlands, resource types and amounts, improvements, fertility and start flags | 414,600 tiles |
| Resource tiles including 4,435 ley lines | 78,768 |
| Coastal lowlands across all three levels | 13,987 |
| Villages | 3,195 |
| Major and city-state starts, with roster, active IDs and inactive city-state slots checked separately | 722 + 1,083 |

### Findings

- Mirror seeds 12345 and 22 had 1,040 and 980 incorrect continent IDs. The Python proxy reported a table length of zero. The game draws from 43 entries. Correcting the bound and wrapping duplicate IDs fixed both cases. Both games also confirmed the existing banana removal behavior.
- Pangaea seeds 731025 and 731026 differed on 2,685 and 3,368 tiles. The script compares an area object with a numeric ID, so it never shifts the landmass. Keeping the direction draw and removing the extra row draw and shift restored the subsequent climate, resources and starts.
- The early capture harness initialized six leader pools before setting player counts. One leader differed on Standard Lakes and another on Large Lakes. We applied player counts first, repeated the first nine cases with their original seeds and checked every active slot in the pre-draw configuration log. Each repeated case counts once.

### Reproduce the checks

```powershell
ctest --test-dir build -R "^(live_profiles|mapdump)$" --output-on-failure
python -B tests/check_mapdump.py captures --direct-setup --cli build/civseed.exe
python -B tests/live_matrix.py captures --config-log GameCoreAppConfig.log
```

CTest replays the 104 matrix cases, 15 earlier captures and the separate Standard Continents and Tiny Mirror regressions above. The Python commands need parsed `capture.json` files and the corresponding local log. Direct single-player launches can omit the Advanced Setup display list. In that case `--direct-setup` requires both gameplay and UI Secret Societies flags, an Apocalypse setting consistent with the comet lake feature and matching GameInfo table fingerprints. To repeat a seed pair in one game process, use `--repeat-seeds` when creating the MapDump copy and collect each batch from a separate log segment. Raw logs, game scripts and saves are excluded.

## Offline comparisons

These offline comparisons used the Python reference with Secret Societies enabled. They covered plot types, map draw counts, available grids at each stage, roster and slot assignments, game RNG state, all 17 final grids and starting plots.

| Cases | Matched | Tiles | Starts |
| --- | ---: | ---: | ---: |
| Map seed 12345, game seed 12344, default counts, random leaders, 17 scripts at six sizes plus Tiny Mirror with Standard starts | 103/103 | 412,320 | 1,795 |
| 77923 / 77922, all 18 scripts on Tiny, Alexander, 3 majors, 4 city-states, five random settings, Standard starts | 18/18 | 41,040 | 126 |
| Kupe, Standard starts, varied sizes, ocean spawns and Shuffle branches | 9/9 | 25,024 | 110 |

**Both additional Mirror cases now match the game.** With mirrored starts (`--start 1`, the Mirror default), seeds 12345 / 12344 and 22 / 21 matched all ten starts each. Resource types differed on four and six tiles respectively. A temporary build that skipped resource ID 0 (bananas) during start balancing matched both Python snapshots at every stage. The main build includes ID 0 based on the earlier Tiny Lakes first-turn captures. Both Mirror cases in the table use `--start 2`.

Run `ctest --test-dir build -R "^profiles$" --output-on-failure` to check the [103 reference digests](tests/profiles.txt). For development, capture requires the sibling Python project, local game scripts and native components, and an XP2 cache with Secret Societies. The matrix command reuses saved snapshots and captures missing cases in separate processes. These dependencies are confined to reference capture.

```powershell
python -B tests/profile_reference.py capture Continents standard 12345 build/continents.gz
python -B tests/profile_reference.py compare build/civseed.exe build/continents.gz --stages
python -B tests/profile_reference.py matrix build/civseed.exe build/test-matrix --stages
```

The [capture tool](tests/profile_reference.py) disables horizontal wrapping for Inland Sea and Tilted Axis per their map initialization functions and supplies the missing `TerrainBuilder.SetContinentType` binding for Mirror. The adapter counts the actual continent rows for Mirror. These adaptations apply only to the capture process.

## Tiny Lakes first-turn results

**15 maps, 34,200 tiles and 150 starts matched.** Captures came from Windows version 1.0.12.74 (1331792), single-player Gathering Storm, Tiny Lakes, Ancient Era, Prince, Standard speed, all pools enabled, no duplicate leaders or civilizations, four major players and six city-states. The reference used the Simplified Chinese selection order. Local mods included Quick Deals, a village reward selector, enhanced wonder notifications and MapDump. No units moved and no cities were founded before capture.

Each row below also uses a **game seed one less than the map seed**. The six settings are world age, resources, start, temperature, rainfall and sea level, in that order. Keep random values (`4`) when replaying. For named leaders use the indicated key with the `LEADER_` prefix. For random rows omit `--leader`.

| Map seed | Player 0 selection | Modes | Settings | Resource tiles | Ley Lines | Lowlands |
| ---: | --- | --- | --- | ---: | ---: | ---: |
| 106 | ALEXANDER | secret-societies | 4 4 1 4 4 4 | 584 | 39 | 38 |
| 109 | ALEXANDER | secret-societies | 3 2 1 3 3 3 | 522 | 33 | 103 |
| 111 | ALEXANDER | secret-societies | 4 3 1 1 2 3 | 566 | 40 | 82 |
| 114 | ALEXANDER | secret-societies | 2 3 1 2 4 3 | 571 | 36 | 87 |
| 117 | ALEXANDER | secret-societies | 2 1 1 1 1 4 | 488 | 34 | 82 |
| 120 | ALEXANDER | secret-societies | 3 3 1 2 1 2 | 603 | 37 | 59 |
| -990943748 | AMANITORE | apocalypse,zombies | 4 4 2 4 4 4 | 552 | 0 | 56 |
| 52884706 | AMBIORIX | dramatic-ages,zombies | 4 4 1 4 4 4 | 545 | 0 | 62 |
| -522081741 | ELEANOR_ENGLAND | dramatic-ages,heroes | 4 4 1 4 4 4 | 552 | 0 | 72 |
| 164960910 | random | standard | 1 3 3 2 2 2 | 562 | 0 | 62 |
| -1109612841 | random | secret-societies | 1 3 3 2 2 2 | 570 | 37 | 65 |
| 490900610 | random | secret-societies | 1 3 3 2 2 2 | 563 | 35 | 61 |
| 1580882998 | random | secret-societies | 1 3 3 2 2 2 | 575 | 39 | 57 |
| 1841189609 | random | standard | 1 3 3 2 2 2 | 584 | 0 | unavailable |
| 1194349970 | random | standard | 1 3 3 2 2 2 | 586 | 0 | unavailable |

The [direct checker](tests/check_mapdump.py) compares terrain, raw area IDs, continents, features, river edges and flows, cliffs, resources and quantities, improvements, river crossings, passability, fertility, hill, mountain, water, lake, wonder, coastal land and start flags. For 13 extended captures, it also cross-checks coastal lowland levels in both Gameplay and UI, giving 27 fields per tile. The two older captures have 26. Rosters, player IDs, starts and 42 inactive city-state slots are checked separately.

The [offline regression](tests/mapdump.cmake) stores SHA-256 digests computed from game data. It includes the ordered arrays, rosters, IDs, hidden slots and starts. The separate tile start flags are derived from starts and checked directly only against raw captures. The CLI receives seeds and setup options. It generates the roster and map itself.

## Why the Python comparison can fail

The original Python project is [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout). Development used a local modification at `296357a`. The game is the reference when the two implementations disagree.

Across 21 varied setups, the initial resources, rosters, 2,142 roster draws and 6,159,998 map draws matched the Python reference. Eight Balanced starts differed on the final map. Direct game captures confirmed the C++ results for all eight. The strict [Python comparator](tests/check_random.py) still reports those differences.

The reference environment skipped resource index 0 (bananas) during nearby resource removal. Changing only the [C++ removal condition](src/starts.cpp#L355) from `>= 0` to `> 0` in a temporary build reproduced all 17 Python map arrays and starts for each Alexander case. That build differed from the game on 4, 3, 4, 9, 2 and 6 tiles respectively. For example, on map 120 the game put Yerevan at tile 1355 and a village at 1523. The Python snapshot had them at 1585 and 1883.

## Compare a new capture

These optional steps require a local game installation and a compatible MapDump v3 checkout of the Python project in a sibling `civ6-seed-scout` folder. Keep logs and saves private. The following example uses the [Alexander setup for map 120](README.md#map-options-and-modes).

1. Run `python tools/extend_mapdump.py build/MapDump` in the C++ project root. It creates a new instrumented copy with coastal lowland support. Use a new output directory.
2. Back up any existing MapDump mod, install the copy in the game's user Mods directory and enable it. Start the game with the exact settings. Wait on turn one for `ui dump written` in `Lua.log`.
3. Before relaunching the game, collect and compare the session. Use the actual capture folder if the seeds differ.

```powershell
$log = "$env:LOCALAPPDATA\Firaxis Games\Sid Meier's Civilization VI\Logs\Lua.log"
python ..\civ6-seed-scout\seedscout\mapgen\capture\collect.py $log --out build/live --no-copy-logs
python tests/check_mapdump.py --leader LEADER_ALEXANDER --digest build/live/Lakes_tiny_m120_g119
```

The checker defaults to `build/civseed.exe`. Supply `--cli` for other paths. Use `--allow-legacy` only for old standard captures without lowlands. The collector groups sessions by the two seeds, so keep separate logs and output directories when testing different settings for the same pair. The checker validates known mode-specific ID tables and rejects unsupported combinations.

To report a mismatch, include both seeds, settings, selected leader, language, modes, version and the first differing field and coordinate. Compare the earliest divergent stage with `--until` and inspect random draws with `--trace`. Raw captures may contain local paths.

## Other tests

* [Fractal vectors](tests/golden.cmake) cover grids, plot heights, percentiles and generator state. Development comparisons included 10,000 base and 10,000 ridge cases against both Python and the local native reference.
* [Map regressions](tests/map_golden.cmake) cover final and intermediate states. The fixed-roster development corpus included 177 sessions across 14 stages.
* [Roster regressions](tests/random_golden.cmake) include negative seeds, named leaders, duplicate exclusions and Kupe. Development also compared 10,000 random and 10,000 Victoria rosters and two 120-map Python corpora.
* [Search tests](tests/scan.cmake) check filters, checkpoint reuse and deterministic output under multiple workers.

These historical comparisons are separate from the 15 game captures. The [Chinese research log](VALIDATION.md) includes the original experiments and commands. Some require local research files, snapshots or a configured Python host that are not distributed here.
