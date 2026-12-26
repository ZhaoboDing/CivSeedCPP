## 简体中文

**CivSeedCPP v0.9.0 将 GPU 批量刷图扩展到自然奇观最终放置阶段。** 全部 18 种地图脚本、103 种有效地图与尺寸组合都可使用。两个版本均可独立运行，无需安装游戏、Python、Lua 或游戏数据库。

### Windows x64 下载

|版本|独立程序|完整包|适用场景|
|---|---|---|---|
|GPU 版|[civseed-gpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe)|[GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip)|支持 Direct3D 11 功能级别 11_0 的显卡，可切换纯 CPU|
|纯 CPU 版|[civseed-cpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe)|[CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip)|无需 Direct3D，适合短任务和没有兼容显卡的机器|

两个 ZIP 内的程序都叫 `civseed.exe`，另含源码、测试、中英文指南及许可。请将两个包分别解压。[SHA-256 校验值](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt)覆盖两个独立程序和两个 ZIP。

### 更新内容

- `scan --backend device` 让基础地形、大洲、火山、河流、湖泊、地貌和自然奇观放置共享显存。GPU 提前淘汰未命中的地图，CPU 为通过筛选的地图继续计算资源、出生点等内容。
- `--backend auto` 根据地图、尺寸、线程数、批量和筛选条件选路。遇到 GPU 初始化、提交或读回错误，自动报告并从首个未处理种子开始用 CPU 续跑。显式指定 GPU 后端时保留错误。**默认仍为 CPU**。
- 优化大洲扩张、火山生成、自然奇观候选计算和出生区域缓存。可用 `--stats` 查看各阶段淘汰数和数据传输量，设置 `CIVSEED_GPU_TIMING=1` 查看 GPU 分阶段耗时。

### 使用 GPU 刷图

```powershell
.\civseed-gpu.exe scan 610000 --map continents --size standard --count 4097 --threads 16 --batch-size 256 --mode secret-societies --wonder paititi --backend auto --stats
```

示例使用独立 GPU 版程序。使用 ZIP 时请将程序名改为 `civseed.exe`。搜索结果按种子升序输出为 CSV，统计写入标准错误。

### 性能与一致性

- Ryzen 7 7800X3D 和 RTX 3070，16 线程，每批 256 张，开启秘密结社并筛选帕依提提。103 组共 421,991 个输入，纯 CPU 用时 188.80 秒，自动模式用时 94.07 秒，吞吐量约为 **2.01 倍**。结果依硬件和筛选条件而异。
- 包括复测在内，累计处理 4,334,270 个输入，命中列表与各阶段淘汰数均与 CPU 一致。另逐格核对 **26,471 张地图、105,966,240 个地块、461,315 个出生点**，14 个阶段零差异。本轮使用 C++ CPU 生成器作为基准，未新增实机采样。

[中文指南](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/README.zh-CN.md) · [性能数据](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/benchmarks/MATRIX.md) · [故障恢复](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/benchmarks/RECOVERY.md) · [既有实机验证](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/VALIDATION.md)

## English

**CivSeedCPP v0.9.0 extends GPU batch scans through final natural wonder placement** across all 18 scripts and 103 supported map and size combinations. Both builds run independently of Civilization VI, Python, Lua and game databases.

### Windows x64 downloads

|Build|Standalone executable|Full package|When to use it|
|---|---|---|---|
|GPU|[civseed-gpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe)|[GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip)|Direct3D 11 feature level 11_0 hardware. CPU mode is also available.|
|CPU only|[civseed-cpu.exe](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe)|[CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip)|Short scans or machines without a compatible GPU. No Direct3D dependency.|

Each ZIP includes `civseed.exe`, sources, tests, bilingual guides and licenses. Extract the packages into separate folders. [SHA-256 checksums](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt) cover both executables and both archives.

### What's new

- `scan --backend device` keeps terrain, continents, volcanoes, rivers, lakes, features and natural wonder placement in shared GPU buffers. The GPU can discard misses early. The CPU continues through resources and starting positions for surviving maps.
- `--backend auto` selects a path using the map, size, worker count, batch size and filters. If GPU setup, submission or readback fails, auto reports the error and resumes on CPU from the first unprocessed seed. Explicit GPU modes propagate errors. **CPU remains the default.**
- Faster continent expansion, volcano generation and wonder candidate evaluation, plus start-region caching. Use `--stats` for rejection counts and transfer volumes. Set `CIVSEED_GPU_TIMING=1` for GPU stage timings.

### Run a GPU scan

```powershell
.\civseed-gpu.exe scan 610000 --map continents --size standard --count 4097 --threads 16 --batch-size 256 --mode secret-societies --wonder paititi --backend auto --stats
```

The example uses the standalone GPU executable. Use `civseed.exe` in the ZIP. Hits go to CSV in ascending seed order and statistics go to stderr.

### Performance and validation

- On a Ryzen 7 7800X3D and RTX 3070 with 16 workers and batches of 256, a Paititi search with Secret Societies scanned 421,991 inputs across 103 profiles in 94.07 seconds on auto versus 188.80 seconds on CPU, or **2.01× the throughput**. Results vary by hardware and query.
- Across 4,334,270 inputs including repeat runs, ordered hits and rejection counts matched the CPU reference. A separate tile comparison covered **26,471 maps, 105,966,240 tiles and 461,315 starts** with zero differences at all 14 checkpoints. This release used the C++ CPU generator as the reference. No new live game captures were taken.

[English guide](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/README.md) · [Benchmarks](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/benchmarks/MATRIX.md) · [Recovery tests](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/benchmarks/RECOVERY.md) · [Earlier in-game validation](https://github.com/ZhaoboDing/CivSeedCPP/blob/v0.9.0/VALIDATION.en.md)
