# Validating CivSeedCPP 0.6.1

**English** · [简体中文及历次实验记录](VALIDATION.md) · [Usage](README.md)

Run the offline suite after [building the project](README.md#build-from-source).

```powershell
ctest --test-dir build --output-on-failure
ctest --test-dir build -R "^mapdump$" --output-on-failure
```

The first command runs all 21 tests. The second runs only the first-turn regression. Neither command needs the game or Python.

## First-turn results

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

The reference environment skipped resource index 0 (bananas) during nearby resource removal. Changing only the [C++ removal condition](src/starts.cpp#L301) from `>= 0` to `> 0` in a temporary build reproduced all 17 Python map arrays and starts for each Alexander case. That build differed from the game on 4, 3, 4, 9, 2 and 6 tiles respectively. For example, on map 120 the game put Yerevan at tile 1355 and a village at 1523. The Python snapshot had them at 1585 and 1883.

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
