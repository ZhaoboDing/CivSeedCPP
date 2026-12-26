# 区域条件与两层搜索 / Region filters and paired seeds

在风云变幻极小千湖，指定蒸汽时代维多利亚，其他领袖和城邦随机。世界年龄选新，资源丰富，传奇开局，气温、海平面、降雨均为标准，4 名玩家和 6 个城邦，关闭额外模式。地图种子 **760219**、游戏种子 **1** 的出生点为 (6,13)。三格帕依提提位于 (4,13)、(5,13)、(5,14)。相邻五格马位于 (3,13)、(4,14)、(6,14)、(5,12)、(6,12)，坐标从零开始。**(5,12) 的马由开局调整补出**。资源初次放置完成时只有四格马。

Use Gathering Storm, Tiny Lakes, Victoria (Age of Steam), random opponents and city-states, New world age, Abundant resources, Legendary starts, standard climate and sea level, four players, six city-states and no extra modes. Map **760219** and game **1** give a start at (6,13), one hex from Paititi. Initial resource generation gives four neighboring horses. The fifth appears during starting adjustments at (5,12). Coordinates are zero-based.

```powershell
.\civseed.exe scan 0 --count 1000000 --game-seed 0 --games 128 --leader victoria --map lakes --size tiny --world-age 1 --resources 3 --start 3 --max-distance 1 --region wonder:1:resource:42=5 --backend auto --threads 16 --stats
```

```powershell
.\civseed.exe scan-games 760219 --game-seed 0 --count 128 --leader victoria --max-distance 1 --min-horses 5 --threads 16
.\civseed.exe generate 760219 --game-seed 1 --leader victoria --detail mapdump --out victoria.json
```

## 搜索语义 / Search semantics

- `scan M --count C --game-seed G --games K` 覆盖从 M 开始的 C 张地图，每张配从 G 开始的 K 个连续游戏种子。默认 K 为 1。命中依次按地图种子、游戏种子升序输出。多游戏种子要求随机名单，允许指定人类领袖。
- `--region wonder:1:resource:42=5` 等价于 `--min-horses 5`。目标默认是帕依提提。多个 `--region` 取交集。以 `start` 或 `wonder` 为中心，按六边形最短距离统计 1 至指定半径的不同地块，排除中心。奇观的所有格子共同构成中心。类别为 `resource`、`terrain`、`feature`，分别读取最终资源、地形、地貌编号。只有出生点条件时可设 `--wonder none`。
- `--stats` 中 `inputs` 计地图，`pairs` 计逻辑组合数，`games_evaluated` 计实际进入内层的组合。设备、区域和出生池计数按地图统计。各 `rejected_*` 按组合统计，和 `matched` 相加等于 `pairs`。`gpu_region_rejected` 已包含在 `rejected_wonders` 中，`pool_rejected` 对应的组合已包含在 `rejected_starts` 中。
- C++ 调用设置 `Search::games` 和 `Search::regions`。多游戏种子时，自定义 `StageFilter` 仅支持 `resources`、`starts` 和 `goodies`，避免将依赖玩家名单的判断错误应用到整张图。内层并行计算，按有限批次输出，无需缓存全部命中。

`scan M --count C --game-seed G --games K` covers C consecutive map seeds from M and K consecutive game seeds from G per map. K defaults to one. Results stream in ascending map/game order. Multiple game seeds require a random roster and allow a fixed human leader. Repeated regions must all match. Each counts distinct tiles in hex rings 1 through the radius, excluding the entire anchor. Use `--wonder none` for start-only queries.

With K > 1, `inputs` counts maps, `pairs` counts logical pairs and `games_evaluated` counts pairs reaching the inner search. Device counters and `pool_rejected` count maps. Stage rejects plus hits equal total pairs. GPU region rejects contribute to wonder rejects and pool rejects contribute to start rejects. In C++, set `Search::games` and `Search::regions`. Custom predicates for multi-game searches run at resources, starts or goodies so the correct roster is visible.

## 性能 / Performance

Ryzen 7 7800X3D，RTX 3070，Windows x64 Release，16 线程，每批 256。使用 [rare_search.py](rare_search.py) 串行运行命令行程序，包含启动、GPU 初始化、内层搜索与 CSV 输出。时间为单轮测量，依硬件和负载而变。[原始计时](results/7800x3d-3070/rare.csv) · [全部命中](results/7800x3d-3070/rare.hits.csv)

Windows x64 Release on a Ryzen 7 7800X3D and RTX 3070, 16 workers, batch 256. Single-process timings include startup, device initialization, inner searches and CSV output. Throughput counts actual map seeds. Each row is a single measurement.

| Maps × games | Backend | Region pruning | Seconds | Maps/s | Games evaluated | Hits |
|---|---|---|---:|---:|---:|---:|
| 4,097 × 32 | cpu | off | 2.680 | 1,529 | 13,440 | 15 |
| 4,097 × 32 | cpu | on | 1.226 | 3,341 | 32 | 15 |
| 4,097 × 32 | auto | off | 1.972 | 2,078 | 13,440 | 15 |
| 4,097 × 32 | auto | on | 1.181 | 3,468 | 32 | 15 |
| 100,000 × 128 | cpu | on | 30.127 | 3,319 | 0 | 0 |
| 100,000 × 128 | auto | on | 14.227 | 7,029 | 0 | 0 |
| 1,000,000 × 128 | auto | on | 117.369 | 8,520 | 128 | 67 |

首组专门从 758000 开始，包含已知的五马命中地图。两层搜索均启用资源检查点复用，关闭区域提前淘汰时仍会跳过没有帕依提提的地图。四次运行的 15 条命中逐字节相同。另一个两马对照区间四次各命中 64 条。其余计时从地图种子 0 开始，游戏种子均从 0 开始。

百万张地图中，897,594 张没有目标奇观，GPU 另淘汰 77,439 张相邻容量不足的地图。剩余 24,967 张进入 CPU 后续阶段，资源上限淘汰 19,249 张，出生池淘汰 5,717 张。最后只需对一张地图实际计算 128 个游戏种子。1.28 亿是覆盖的逻辑组合数，并没有完整生成 1.28 亿局。第一组对照、旧版复核与逐格对比都未发现漏筛，未对整个组合空间逐局独立穷举。

The first block begins at map 758000 to include a known five-horse match. Both paths reuse the resources checkpoint and reject absent wonders. The four CSVs matched byte for byte, as did a two-horse control with 64 hits. Other rows begin at map 0. Game seeds begin at 0 throughout.

Of one million maps, 897,594 lacked Paititi. The GPU discarded 77,439 more for insufficient neighboring sites. Of the 24,967 survivors, resource bounds removed 19,249 and major start pools removed 5,717. Only one map required 128 actual rerolls. The 128 million logical pairs were covered by these bounds. Independent checks sampled the search space and found no missed hits. They did not regenerate every pair separately.

## 提前淘汰 / Safe early rejection

1. [GPU 放置与筛选](../src/post.hlsl)在确定目标奇观后、回传格子前检查马和铁的相邻容量，涵盖所有相邻的裸露合适地形，暂不扣除后续资源冲突。另支持最多八条半径不超过六的奇观地形、地貌或马铁容量条件。绿洲、地热裂缝可能稍后出现，延至 CPU 检查。超出 GPU 能力的条件继续由 CPU 处理。支持此步骤的后端是 `device` 和 `resident`。
2. [CPU 区域检查](../src/region_filter.cpp)在资源阶段保留现有马、铁和后续可能增加的格子。标准开局不会额外放置马铁。平衡开局允许移除资源，传奇开局在初选时可能清除加成资源。每个主要文明最多补一格马和一格铁。
3. [出生池](../src/starts.cpp)复用同一地图的初选结果。分别考虑普通陆地名单和库佩占用海洋出生位的情况。按脚本使用轴坐标方形范围检查补资源的可能性。对可能海上出生的玩家和镜像地图，跳过依赖普通陆地位置的距离淘汰。
4. [内层搜索](../src/scan.cpp)在资源检查点分支。每局单独处理偏好、城邦和开局资源调整。最终判定重新读取出生点和资源格。使用 `--no-prune` 关闭新增的区域及出生池提前淘汰，保留原有的奇观、地形等筛选。

The device and resident paths check horse and iron site capacity before returning tile data. They also handle up to eight extra wonder-centered rules through radius six for terrain, stable features and potential horse or iron sites. Later oases and fissures, larger regions and unsupported conditions are checked on the CPU. The CPU bounds account for removals and at most one addition per major for each of horses and iron. Land and ocean-slot pools are considered separately. The adjustment search follows the script's axial square. Distance-based pruning of land picks is skipped for Mirror and possible human ocean starts. Each surviving pair resolves biases and adjustments independently, then checks the final grid. `--no-prune` disables the added regional and start-pool shortcuts.

## 复现验证 / Reproduce

```powershell
ctest --test-dir build-cpu-only -j 5 --output-on-failure
ctest --test-dir build-post -j 5 --output-on-failure
.\build-post\tests\batch_tests.exe --paired-sweep
.\build-post\tests\batch_tests.exe --device-sweep 911000 257
python benchmarks/rare_search.py build-cpu-only/civseed.exe build-post/civseed.exe rare.csv --long 1000000
```

- [差异测试](../tests/batch.cpp)包含每个种子组合从头独立生成的对照，检查传奇补马、平衡和标准开局、多格奇观去重、库佩、负种子、上界、输出顺序及设备故障续跑。对 103 种组合，逐格比较 1,236 个种子对在资源、出生点和村庄阶段的 4,947,840 格。另外每种组合测试 129 张地图 × 3 个游戏种子，比较无区域剪枝 CPU、剪枝 CPU 与 GPU 的命中。独立的 14 阶段回归覆盖 26,471 张地图、105,966,240 个地块和 461,315 个出生点。
- 本轮没有新实机采样。针对游戏种子 1，用 v0.9.0 的 `device` 在相同的一百万张图中输出所有含帕依提提的开局，再按最终马数和距离过滤。102,406 张中只有 760219 满足。再用 v0.9.0 纯 CPU 版对这张图枚举 0～127，输出与新版的 67 条命中逐字节一致。

Tests include independently generated pairs, multiple start settings, overlapping wonder rings, Kupe, seed boundaries and failure recovery. Across all 103 profiles, the paired sweep compares 1,236 pairs and 4,947,840 tiles at resources, starts and goodies. It also compares 129 maps × 3 games per profile across CPU with and without regional pruning and GPU. The separate 14-stage sweep covers 26,471 maps, 105,966,240 tiles and 461,315 starts. No new in-game captures were used. For game seed 1, the previous v0.9.0 device backend returned 102,406 Paititi maps from one million. Filtering that CSV found only map 760219. The v0.9.0 CPU scan of all 128 game seeds on that map reproduced the 67 ordered hits byte for byte.
