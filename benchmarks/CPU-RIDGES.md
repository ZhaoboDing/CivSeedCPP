# CPU 山脊与大陆分区优化

本文记录第一轮改动。后续普通刷图优化及相同种子复测见 [CPU-HOT.md](CPU-HOT.md)。

同机五轮中位数，单位为秒。对照 [CivSeedCPP 3e7a7bf](https://github.com/ZhaoboDing/CivSeedCPP/tree/3e7a7bf058db09b1146e67bb519e909474ace083)、本轮 [90f7c4e](https://github.com/ZhaoboDing/CivSeedCPP/tree/90f7c4e1d417e89474ec387f2345dd45acd9a6a8) 和 [Civ6SeedLab-CPP 17a81a4](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1)。[逐轮计时与 CSV 摘要](results/7800x3d-3070/cpu-ridges.csv) · [复测脚本](cpu_compare.py)

| 标准地图 | 任务 | 优化前 | 优化后 | 本项目耗时变化 | SeedLab | 命中种子对 |
|---|---|---:|---:|---:|---:|---:|
| 千湖 | 列出玩家 0 出生点 | 2.843 | 2.553 | −10.2% | 1.210 | 4096 |
| 千湖 | 每图 1 局 | 1.564 | 1.219 | −22.0% | 0.700 | 1 |
| 千湖 | 每图 32 局 | 1.579 | 1.291 | −18.2% | 2.396 | 11 |
| 千湖 | 固定地图换 4096 局 | 0.535 | 0.546 | +2.0% | 0.358 | 1443 |
| 大陆 | 每图 1 局 | 2.254 | 1.637 | −27.4% | 0.895 | 0 |
| 大陆 | 每图 32 局 | 2.263 | 1.719 | −24.0% | 1.794 | 0 |

除了第一行，均要求蒸汽时代维多利亚紧邻帕依提提，奇观一环至少三格马，含开局补放。固定图为 345002，其余地图种子为 344960–349055。游戏种子从 1 递增。标准尺寸，新世界，温度、降雨、海平面标准，丰富资源、传奇开局，开启秘密结社，8 名玩家、12 城邦。地图区间有意包含一个已知命中。

每图 32 局时，优化后的千湖吞吐是 SeedLab 的 1.86 倍，大陆为 1.04 倍。旧版在千湖上已有提前淘汰优势。大陆两种任务都没有命中，主要衡量排除候选的成本。固定地图只生成一次地形，五轮耗时范围重叠，未测得加速。每图一局仍是 SeedLab 用时更短。

## 两项改动

- [山脊](../src/ridges_avx2.cpp)按列并行计算 32 格，通过随机流跳步使每个通道得到原顺序的随机值。使用整数距离、方向和比值表，保留两次截断。AVX2 只用于无跟踪器、带噪声、64×32 或 128×64 的高度场，最多 40 块板块且权重和至多 16。其余情况保留标量逻辑。
- [大陆分区](../src/continents.cpp)先从边缘扩散一次，再从每个新中心只更新距离变短的格子。距离相同时保留早到来源，选择下一个中心时按原队列顺序取最远层的最后一格。最后仍从所有中心统一分配大陆编号。两项算法均参考 SeedLab，见[许可说明](../THIRD_PARTY_NOTICES.md)。

另取上述前 512 张标准千湖，单线程，先用种子 0 预热。两版交替运行五轮，每轮对 512 张取均值，下表为每张微秒数。山脊从 `LakesPrefix` 完成五个分形场后计时到 `finish()`，大陆只计 `stamp_continents()`，排除 `recalculate()`。

| 阶段 | 五轮优化前 | 五轮优化后 | 中位数之比 |
|---|---|---|---:|
| 两个山脊场 | 622.14 / 617.51 / 601.40 / 595.82 / 601.21 | 28.87 / 30.66 / 30.52 / 28.95 / 29.19 | 20.60× |
| 大陆分区 | 315.28 / 317.33 / 306.29 / 302.01 / 305.86 | 241.85 / 252.43 / 250.34 / 242.42 / 238.53 | 1.26× |

## 结果核对

1. 本项目新旧版本六组搜索的 CSV 逐字节一致。与 SeedLab 比较时，五组带条件任务核对种子对、玩家坐标、距离和马数，结果一致。只列出生点时有 28 张玩家坐标不同，优化前后相同。两款工具各自输出的 CSV 字段不同，墙钟计时包含各自的启动、生成、筛选、写盘及退出。
2. 新旧静态库逐阶段核对 9,840 张地图。包括千湖、大陆各 4,096 张，游戏种子 1，另有 103 种地图尺寸组合各 16 张，覆盖有符号和无符号边界、地图选项及游戏模式变化。14 阶段均按 [same](../tests/batch.cpp) 比较格子数组、区域、河道、名单、出生点以及两个随机流的状态和抽数。共 43,756,032 格，未发现差异。
3. [单元测试](../tests/unit.cpp)将山脊与逐次跟踪的标量结果比较，将分区与每次重新执行完整广度优先搜索的结果比较。启用和关闭 AVX2 的纯 CPU 构建各通过 40 项 CTest，包含既有首回合实机摘要。此次没有新开游戏采集存档。
4. [分阶段对照](compare_stages.py)另测 2,060 张图、8,246,400 格，新旧版在大陆和火山阶段完全一致。GPU 构建的 6 项专项测试通过，包含 `device_stages` 的 3,605 张地图、14 阶段逐格对照，以及 `device_geology` 的 4,626 张地质阶段对照。各测试集可能重叠。

## 复测

Windows x64，Ryzen 7 7800X3D，16 线程，LLVM-MinGW Clang 23.1.8，Ninja Release。两版 CivSeedCPP 均用 `-DCIVSEED_D3D11=OFF`。SeedLab 用同一工具链，配合 `-DCMAKE_C_COMPILER=clang`、`-DBUILD_TESTING=OFF` 和 `"-DCMAKE_CXX_FLAGS=-include exception -include algorithm -include mutex"` 补齐标准头文件。未改动 SeedLab 算法。

按[构建步骤](CPU-REPRO.md)准备基线、第一轮和 SeedLab 的可执行文件。脚本轮换三者的运行顺序，计时后再读取并校验输出文件。结果文件使用新路径。下方另将阶段对照程序分别与各版的头文件和静态库编译链接。

```powershell
python benchmarks/cpu_compare.py build-cpu/3e7a7bf/civseed.exe build-cpu/90f7c4e/civseed.exe build-cpu/lab/seedlab.exe build-cpu/ridges.csv
foreach ($id in '3e7a7bf','90f7c4e') {
    $build = "build-cpu/$id"
    clang++ -std=c++20 -O3 "-Ibuild-cpu/src-$id/include" -static benchmarks/compare_stages.cpp "$build/libcivseed.a" -o "$build/compare_stages.exe"
    if ($LASTEXITCODE) { throw "Stage comparison build failed for $id" }
}
python benchmarks/compare_stages.py build-cpu/3e7a7bf/compare_stages.exe build-cpu/90f7c4e/compare_stages.exe
```
