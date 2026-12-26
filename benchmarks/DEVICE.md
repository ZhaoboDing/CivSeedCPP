# 从基础地形到自然奇观的 GPU 筛选 / GPU map screening

本文保留首次实现的数据流与基准。并行扩张后的结果见[最新 GPU 分阶段计时与实测](GPU-STAGES.md)。

`scan --backend device` 适用于原生 Windows DirectCompute 版。保留 `--backend cpu`、`--backend resident` 和原有自动选择策略。固定地图重抽游戏种子仍使用 `scan-games`。

The opt-in `device` backend keeps each map on the GPU from terrain generation through final natural wonder placement. `resident` runs continents and volcanoes on the CPU. Both modes use the CPU after placement to restore survivors and complete the map. The CPU-only build remains independent of Direct3D.

## 数据流 / Data flow

1. CPU 解析种子和地图选项。每个输入上传 64 字节，包含初始地图随机状态、地形参数和火山计算用的世界年龄。邻接表与二进制浮点舍入修正表按配置初始化一次。
2. 基础地形筛选通过的地图在显存中连续排列。`indexStage` 根据地形元数据恢复每张幸存地图的随机状态，用设备端数量驱动间接调度。若陆块生成仍需重试，CPU 会在这一轮奇观放置结束后读固定长度的状态记录并继续提交。已完成的结果保留，只有新通过的地图进入下一轮大洲及后续阶段。
3. [大洲与火山内核](../src/continents.hlsl) 并行划分连通区域，按最小格号确定同面积区域的先后顺序。大洲种子的扩张使用固定队列和方向顺序。小岛按轴向坐标的质心归属。火山边界距离并行计算，地形变化和抽签依赖列遍历顺序，单张地图内按顺序处理。第二轮保留原表的整数键遍历顺序和删除式洗牌。镜像地图沿用基础地形中的大洲分配，跳过常规火山步骤。
4. [后续内核](../src/post.hlsl) 直接读取同一份显存中的地形、大洲与火山修改和随机状态，继续河流、湖泊、地貌、奇观候选和最终放置。无中间地图上传。未通过河流或奇观条件的地图只返回状态记录。若存在较早阶段的自定义回调，会延后相应淘汰，以保证回调可见的地图和执行次序。
5. [CPU 恢复](../src/batch.cpp) 只处理幸存记录。普通地图每格用一个字节保存原始地形，另一个字节保存大洲与火山后的高程或火山标记。另有河段、地貌与奇观的修改记录。CPU 重建区域元数据和悬崖，执行适用的后续地裂、低地、资源和出生点逻辑。下一批 GPU 计算与本批 CPU 恢复可重叠。

`post_upload=0` reports zero per-map uploads after terrain. The driver can still read fixed-size headers between retry windows. Only survivors return tiles. Compare `readback_bytes + post_readback` across backends. These counters measure application buffer copies, excluding setup tables and driver overhead. Cliffs and detailed CPU area metadata are reconstructed after the GPU has selected the wonders.

## 逐格验证 / Differential tests

- [device_stages](../tests/batch.cpp) 比较全部 103 种有效地图与尺寸组合，每种 35 张，地图种子 −13 至 21，游戏种子 −4。秘密结社、天启和随机环境选项，批次为 32 加 3。对照独立 CPU 生成流程，逐阶段比较随机状态、地块、区域、大洲、火山、河流、地貌、悬崖、奇观、低地、资源、出生点等。共 3,605 张、14,431,200 格、62,825 个出生点，14 个阶段均一致。
- `post_pipeline` 还检查筛选顺序、空批次、稀疏槽位、回调及上传量。另用五种地图在无符号 32 位种子上限附近对比 1,289 个输入，包含 512 张整批和尾批，命中 CSV 与各阶段淘汰数一致。
- The reference is the CPU generator. These tests do not invoke the game. Each profile checks all 14 stages, including resource quantities, starting positions and both RNG streams.

## 实测 / End-to-end scans

Ryzen 7 7800X3D，RTX 3070，Windows Release。每轮从种子 100000 开始，批次 256，秘密结社。16 线程每组 4,096 个种子，正反顺序各一次，按总种子数除以两轮总耗时。4 线程每组 2,048 个种子，一次。包括进程启动、设备初始化、筛选、幸存地图的资源和出生点以及 CSV 输出。每组逐字节核对有序 CSV，并比较各阶段淘汰数。

Rates are seeds per second including startup, GPU setup, CPU completion and CSV output. Each row compares identical inputs and verifies ordered hits and rejection counts. All queries search for Paititi except the last two. Transfer figures include both readback counters.

| 查询 / Query | CPU 16 | resident 16 | device 16 | CPU 4 | resident 4 | device 4 |
|---|---:|---:|---:|---:|---:|---:|
| lakes tiny | 4129 | 4857 | 3869 | 1137 | 2275 | 2568 |
| lakes standard | 2486 | 2916 | 2093 | 668 | 1313 | 1617 |
| continents standard | 1849 | 2988 | 1893 | 502 | 1641 | 1578 |
| pangaea standard | 2623 | 3125 | 2512 | 738 | 1603 | 1739 |
| archipelago standard | 3277 | 3425 | 2490 | 925 | 1695 | 1882 |
| inland-sea standard | 2950 | 2975 | 2302 | 826 | 1407 | 1816 |
| continents standard · 奇观 20 + 河流 ≥430 | 2043 | 3100 | 1902 | 547 | 1927 | 1581 |
| mirror tiny | 4348 | 5363 | 5399 | 1214 | 3145 | 3291 |
| continents standard · 无奇观条件 | 1403 | 2006 | 1825 | 383 | 777 | 822 |

### 每个输入种子的平均传输字节数 / Mean bytes per input, 16 threads

| 查询 / Query | resident 回传 | device 回传 | 回传变化 | resident 上传 | device 上传 |
|---|---:|---:|---:|---:|---:|
| lakes tiny | 2807 | 1030 | -63.3% | 1212 | 64 |
| lakes standard | 6165 | 3090 | -49.9% | 2340 | 64 |
| continents standard | 5606 | 2545 | -54.6% | 2340 | 64 |
| pangaea standard | 5700 | 2620 | -54.0% | 2340 | 64 |
| archipelago standard | 5182 | 1670 | -67.8% | 2340 | 64 |
| inland-sea standard | 5421 | 2343 | -56.8% | 2340 | 64 |
| continents standard · 奇观 20 + 河流 ≥430 | 4754 | 485 | -89.8% | 2340 | 64 |
| mirror tiny | 4704 | 255 | -94.6% | 1212 | 64 |
| continents standard · 无奇观条件 | 10964 | 15510 | 41.5% | 2340 | 64 |

4 线程下，`device` 在 9 组查询中有 7 组吞吐量最高。标准千湖从 `resident` 的 1,313 提升到 1,617 个种子/秒。16 线程下，`resident` 在 8 组领先。镜像的两者相差不到 1%。标准大陆组合条件减少约 90% 回传，但同样条件下 16 线程吞吐下降约 39%。不指定奇观时所有地图都要回传，传输量和 CPU 恢复成本更高。

The 4-thread device backend led seven of the nine comparisons. With 16 threads, resident led eight. Mirror differed by less than 1%. Lower traffic alone did not predict higher throughput. The ordered flood queues and volcano walk still serialize work within a map. The timing data cover whole scans and do not isolate kernel costs. Automatic selection is unchanged.

## 复现 / Reproduction

[16 线程原始数据](results/7800x3d-3070/device-16t.csv) · [4 线程原始数据](results/7800x3d-3070/device-4t.csv) · [驱动代码](../src/d3d11.cpp) · [筛选代码](../src/scan.cpp)

```powershell
ctest --test-dir build-post -R 'device_stages|post_pipeline' --output-on-failure
python benchmarks/resident_scan.py build-cpu-only/civseed.exe build-post/civseed.exe device-16t.csv --device --threads 16 --count 4096 --repeat 2
python benchmarks/resident_scan.py build-cpu-only/civseed.exe build-post/civseed.exe device-4t.csv --device --threads 4 --count 2048 --repeat 1
```
