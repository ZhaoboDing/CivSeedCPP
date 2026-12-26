## 简体中文

CivSeedCPP v0.8.0 为全部 **18 种地图脚本、103 种有效地图与尺寸组合**加入 GPU 地形生成与筛选。17 种随机地图各有六种尺寸，镜像地图仅支持极小尺寸。两个版本均可独立运行，无需安装游戏、Python、Lua 或游戏数据库。

### Windows x64 下载

|版本|独立程序|完整包|适用场景|
|---|---|---|---|
|GPU 版|[civseed-gpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/civseed-gpu.exe)|[GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/CivSeedCPP-0.8.0-win64-gpu.zip)|支持 Direct3D 11 功能级别 11_0 的显卡，可切换纯 CPU|
|纯 CPU 版|[civseed-cpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/civseed-cpu.exe)|[CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/CivSeedCPP-0.8.0-win64-cpu.zip)|无需 Direct3D，适合短任务和没有兼容显卡的机器|

两个 ZIP 内的程序都叫 `civseed.exe`，另含源码、测试、中英文指南及许可。请将两个包分别解压。[SHA-256 校验值](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/SHA256SUMS.txt)覆盖两个独立程序和两个 ZIP。

### 更新内容

- GPU 负责分形场、陆块连通性与重试、岛屿、山脊、气候、浅海和地形组合筛选。仅通过筛选的地图回传格子数据。CPU 继续生成河流、自然奇观、资源和出生点，并与下一批 GPU 计算并行。
- 支持组合设置陆地、丘陵、山脉和指定地形的最低格数，按阶段检查河流、奇观及资源。固定地图换游戏种子时可复用地图状态和出生区域缓存。
- **默认仍使用 CPU。** GPU 版可用 `--backend auto` 自动选择，或用 `scan --backend terrain` 强制使用 GPU 地形流水线。`--stats` 将各阶段淘汰数和数据传输量写到标准错误，CSV 按种子顺序输出。

### 验证与性能

CPU 与 GPU 对照覆盖 4,339 张地图、17,399,280 格和 75,745 个出生位，14 个阶段未发现差异。此次验证以 CPU 生成器为参照，既有实机验证记录单独列出。

在 Ryzen 7 7800X3D 和 RTX 3070 上，新增的 15 种地图各扫描 4,096 个种子时，整体吞吐量达到纯 CPU 的 1.38 倍。另测的 70 组短任务每组 512 个种子，纯 CPU 均更快。单轮计时包含进程启动及设备初始化，实际表现取决于硬件和筛选条件。

[中文指南](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/README.zh-CN.md) · [性能数据](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/benchmarks/TERRAIN.md) · [实机验证记录](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/VALIDATION.md)

## English

CivSeedCPP v0.8.0 adds GPU terrain generation and filtering for **18 map scripts and all 103 supported map and size combinations**. Seventeen scripts support all six sizes. Mirror supports Tiny only. Both builds run independently of Civilization VI, Python, Lua and game databases.

### Windows x64 downloads

|Build|Standalone executable|Full package|When to use it|
|---|---|---|---|
|GPU|[civseed-gpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/civseed-gpu.exe)|[GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/CivSeedCPP-0.8.0-win64-gpu.zip)|Direct3D 11 feature level 11_0 hardware. CPU mode is also available.|
|CPU only|[civseed-cpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/civseed-cpu.exe)|[CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/CivSeedCPP-0.8.0-win64-cpu.zip)|Short scans or machines without a compatible GPU. No Direct3D dependency.|

Each ZIP includes `civseed.exe`, sources, tests, bilingual guides and licenses. Extract the packages into separate folders. [SHA-256 checksums](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.8.0/SHA256SUMS.txt) cover both executables and both archives.

### What's new

- The GPU handles fractals, landmass connectivity and retries, island layers, ridges, climate, coastal waters and terrain filters. Only surviving maps return tile data. The CPU processes rivers, wonders, resources and starts while the GPU works on the next batch.
- Combine minimum counts for land, hills, mountains and individual terrain IDs with later checks for rivers, wonders and resources. Fixed-map game-seed scans reuse map state and starting regions.
- **CPU remains the default.** In the GPU build, select `--backend auto` for automatic routing or `scan --backend terrain` to require the GPU terrain pipeline. Use `--stats` for rejection and transfer counts on stderr. CSV output stays in seed order.

### Validation and performance

The CPU and GPU paths matched at all 14 checkpoints across 4,339 maps, 17,399,280 tiles and 75,745 starting slots. This comparison used the CPU generator as the reference. Earlier in-game captures are documented separately.

On a Ryzen 7 7800X3D and RTX 3070, scanning 4,096 seeds for each of the 15 newly accelerated scripts delivered 1.38× the aggregate CPU-only throughput. CPU-only runs were faster in all 70 short tests of 512 seeds each. These single-run measurements include process startup and device initialization. Results vary with hardware and filters.

[English guide](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/README.md) · [Benchmark results](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/benchmarks/terrain-results.csv) · [In-game validation](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.8.0/VALIDATION.en.md)

## PowerShell 示例 / Examples

```powershell
.\civseed-gpu.exe scan 100000 --count 4096 --map shuffle --size standard --mode secret-societies --threads 16 --backend terrain --min-land 907 --min-hills 181 --min-mountains 22 --min-terrain 4=45 --stats
.\civseed-cpu.exe scan 100000 --count 4096 --map shuffle --size standard --mode secret-societies --threads 16 --backend cpu --min-land 907 --min-hills 181 --min-mountains 22 --min-terrain 4=45 --stats
```

感谢原始 Python 项目 / Thanks to the original Python project [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout).

[完整改动 / Full changelog](https://github.com/ZhaoboDing/CivSeedCPP/compare/v0.7.0...v0.8.0)
