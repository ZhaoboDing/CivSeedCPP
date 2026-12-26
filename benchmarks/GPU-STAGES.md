# GPU 分阶段耗时和并行扩张 / GPU stage timings and parallel expansion

本页记录第一次并行扩张的性能。后续陆块、河流和奇观优化以及新的自动选择策略见[最新实测](RECOVERY.md)。

在 Ryzen 7 7800X3D、RTX 3070 上使用 Windows Release 版。场景从地图种子 100000 开始，秘密结社，批量 256。GPU 时间和整次刷图吞吐分别测量。

## GPU 计时 / GPU timestamps

为 `--backend device` 设置环境变量 `CIVSEED_GPU_TIMING=1` 后，[Direct3D 11 调度代码](../src/d3d11.cpp) 使用时间戳和 `D3D11_QUERY_TIMESTAMP_DISJOINT`，在各阶段之间插入标记。查询结果在原有的批次读回之后收集。每个 `gpu_us_*` 是整个命令中该阶段累计的微秒数，包含重试窗口。`gpu_windows` 为有效窗口数，`gpu_disjoint` 为丢弃数。常规运行不会创建查询。

以下表格按每个输入种子的 GPU 微秒数统计。每组 2,048 个种子，16 个 CPU 线程，目标帕依提提（Paititi），交换优化前后顺序各一次。两版分别使用相同的计时代码，命中 CSV 和阶段淘汰数逐项相同，所有时间戳窗口均有效。GPU 总计覆盖陆块生成到奇观放置，包含期间的设备指令、重试和缓冲区操作。它不含初始化、最终回传及 CPU 后续生成。

| 地图 | 大洲原版 | 大洲优化 | 火山原版 | 火山优化 | GPU 原版 | GPU 优化 | GPU 时间减少 |
|---|---:|---:|---:|---:|---:|---:|---:|
| lakes tiny | 75.03 | 3.21 | 7.39 | 3.21 | 141.66 | 63.87 | 54.9% |
| lakes standard | 212.50 | 6.74 | 14.57 | 5.61 | 350.15 | 133.67 | 61.8% |
| continents standard | 220.34 | 9.96 | 10.15 | 3.27 | 392.23 | 173.99 | 55.6% |
| archipelago standard | 182.43 | 27.01 | 8.75 | 3.17 | 278.08 | 115.87 | 58.3% |
| pangaea standard | 180.58 | 8.01 | 9.23 | 3.78 | 276.03 | 104.69 | 62.1% |
| inland-sea standard | 203.41 | 7.00 | 15.68 | 5.24 | 322.80 | 138.42 | 57.1% |

### 优化后每阶段微秒 / Optimized GPU microseconds per seed

| 阶段 | 极小千湖 | 标准千湖 | 标准大陆 | 标准群岛 | 标准盘古 | 标准内海 |
|---|---:|---:|---:|---:|---:|---:|
| landmass | 1.50 | 2.35 | 71.12 | 0.10 | 3.45 | 0.12 |
| layers | 0.02 | 0.02 | 0.04 | 2.31 | 0.02 | 0.90 |
| ridges | 5.92 | 9.76 | 6.48 | 19.15 | 5.82 | 5.49 |
| terrain | 2.80 | 3.95 | 3.41 | 3.23 | 3.69 | 3.47 |
| index | 0.28 | 0.03 | 0.04 | 0.03 | 0.03 | 0.03 |
| continent | 3.21 | 6.74 | 9.96 | 27.01 | 8.01 | 7.00 |
| volcano | 3.21 | 5.61 | 3.27 | 3.17 | 3.78 | 5.24 |
| river | 25.03 | 53.59 | 31.71 | 22.35 | 38.68 | 33.45 |
| feature | 11.29 | 22.84 | 28.99 | 26.18 | 23.77 | 17.42 |
| wonder | 3.85 | 8.35 | 8.34 | 4.72 | 7.28 | 13.53 |
| placement | 6.77 | 20.43 | 10.62 | 7.63 | 10.16 | 51.77 |
| total | 63.87 | 133.67 | 173.99 | 115.87 | 104.69 | 138.42 |

- `landmass` 包含初始陆块及重试，`layers` 包含脚本特有的局部起伏和叠加图层，`ridges` 包含全图山脊及地块分类，`terrain` 包含气候场、海岸及地形筛选。`index` 恢复显存槽位与随机状态。
- `continent` 包含连通区域和大洲分配，`volcano` 包含两轮火山放置。`river` 生成河流及筛选，`feature` 合并了湖泊、泛滥平原、冰层和植被。`wonder` 计算候选，`placement` 最终放置并打包幸存记录。单次调度内合并的工作只报告合计耗时。
- 优化后的主要耗时随地图变化。标准大陆陆块生成和重试占约 41%，千湖和盘古以河流为主，标准内海奇观放置与打包占约 37%。标准群岛仍有较多孤岛与海域，质心附近查找标签的开销值得继续测量。

## 并行算法与验证 / Correctness

[内核源码](../src/continents.hlsl) 以面积和最小格号为复合排序键，并行选取大洲核心。受陆块边界约束的扩张每轮同时处理最多 256 个队列元素。相邻格冲突按父节点顺序和原方向顺序取最小值，再用前缀和把获胜格按序写入队列。写入标签和队列各有同步点，两个字段共享同一组内存。无障碍的扩张按六边形距离搜索最近的有标签格，岛屿质心同距时按大洲顺序，最后补齐山脉和湖泊时按格号顺序。

火山阶段并行计算边界距离、山峰邻居数和按列排列的候选位图。顺序遍历只访问置位格。高程跨越山峰阈值时更新六邻域的计数，保持原有排除距离、抽签次序和第二轮洗牌。

[差异测试](../tests/batch.cpp) 以独立 CPU 流程为基准。所有 103 种组合共 3,605 张地图、14,431,200 格、62,825 个出生点，14 个阶段逐格一致。额外的 `device_geology` 覆盖千湖、大陆、群岛、内海、原始大陆和盘古，在标准和巨型地图上比较大洲及火山两个阶段、随机状态和地图数组。共 4,626 张、28,570,176 格，覆盖整批与 1 张尾批、天启、不同海平面和世界年龄、接近 32 位上限的种子，零差异。本轮不涉及游戏实机采集。

## 实际刷图 / End-to-end throughput

以下单位为每秒处理的种子数。关闭 GPU 计时，包含进程启动、设备初始化、实际筛选、幸存地图的资源和出生点计算以及 CSV 输出。16 线程每组 4,096 个种子，正反顺序各执行一次，按总输入数除以总时间。4 线程每组 2,048 个种子，一次。默认目标帕依提提（Paititi）。最后两项是标准大陆的组合筛选和无奇观筛选。相同场景核对完整有序命中 CSV 和各阶段淘汰数。

| 地图 | CPU 16 | resident 16 | device 16 | CPU 4 | resident 4 | device 4 |
|---|---:|---:|---:|---:|---:|---:|
| lakes tiny | 4117 | 4905 | 5548 | 1193 | 2286 | 2981 |
| lakes standard | 2462 | 2900 | 3913 | 693 | 1313 | 2030 |
| continents standard | 1855 | 2918 | 3209 | 516 | 1621 | 2383 |
| pangaea standard | 2654 | 3112 | 4450 | 770 | 1591 | 2520 |
| archipelago standard | 3314 | 3348 | 4129 | 946 | 1803 | 2734 |
| inland-sea standard | 2939 | 3015 | 4183 | 876 | 1394 | 2145 |
| continents standard · 奇观 20 + 河流 ≥430 | 2000 | 3190 | 3354 | 561 | 1945 | 2280 |
| mirror tiny | 4533 | 5317 | 5684 | 1311 | 3125 | 3546 |
| continents standard · 无奇观条件 | 1414 | 1987 | 2425 | 392 | 766 | 899 |

9 组 16 线程查询中，`device` 相对 `resident` 提升约 5% 至 43%，中位数约 22%。4 线程下这 9 组查询也都由 `device` 领先。差距较小的查询对机器负载、显卡和批量更敏感。实测只覆盖表中的配置，未修改 `auto` 策略。

### English summary

On a Ryzen 7 7800X3D and RTX 3070, `device` outperformed `resident` across the nine queries at both thread counts. The 16-thread improvement ranged from 5% to 43% with a median of 22%. The CPU-only backend remains available. All three backends produced identical ordered CSV output and stage rejection counts for each query.

The first table compares GPU microseconds per input seed before and after the changes. The second breaks down the optimized stages. Timings include retry windows. Disjoint queries invalidate the run. The last table reports wall-clock seeds per second with timing disabled. Standard Continents now spends the most GPU time on initial landmass generation and retries. Rivers dominate Lakes and Pangaea. Placement and output packing dominate Inland Sea.

The constrained flood processes up to 256 parents at a time. Atomic priorities encode the original parent and direction order. A prefix sum preserves the order of the resulting queue. Unrestricted expansion queries the nearest labelled hex ring with separate tie rules for island centroids and final labels. Parallel masks skip irrelevant volcano candidates. Cached peak counts are updated after each elevation change, preserving RNG order. The 14-stage comparison covered 3,605 maps across all 103 supported profiles. A further 4,626 maps tested both geology stages against the CPU implementation.

### 复现 / Reproduction

[GPU 时间戳](results/7800x3d-3070/timed-wave.csv) · [16 线程](results/7800x3d-3070/wave16.csv) · [4 线程](results/7800x3d-3070/wave4.csv) · [脚本](gpu_stages.py)

```powershell
ctest --test-dir build-post -R 'device_stages|device_geology|post_pipeline' --output-on-failure
python benchmarks/gpu_stages.py build-post/civseed.exe timings.csv --count 2048 --repeat 2
python benchmarks/resident_scan.py build-cpu-only/civseed.exe build-post/civseed.exe wave16.csv --device --threads 16 --count 4096 --repeat 2
python benchmarks/resident_scan.py build-cpu-only/civseed.exe build-post/civseed.exe wave4.csv --device --threads 4 --count 2048 --repeat 1
```

若有加入相同计时功能的优化前版本，可在计时命令添加 `--baseline <exe>`。单次分析可直接设置 `$env:CIVSEED_GPU_TIMING="1"` 并运行 `scan --backend device --stats`。进行整次吞吐测试时请移除该环境变量。
