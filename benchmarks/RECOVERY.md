# GPU 自动选择与故障恢复 / GPU selection and recovery

## 用法 / Usage

```powershell
.\civseed.exe scan 100000 --map continents --size standard --mode secret-societies --count 65537 --threads 16 --batch-size 256 --backend auto --stats
```

- 当前 `auto` 策略详见 [103 种组合实测](MATRIX.md)。下文记录最初 7 种自动加速组合的历史数据。默认后端仍为 CPU。
- `device_maps` 统计由全显存路径完成的输入数，含提前淘汰的地图。`gpu_maps` 包含其他 GPU 路径。`post_upload=0` 代表初始地形之后没有逐图上传。自动模式遇到 GPU 创建、提交或读回异常时会报告错误并用 CPU 完成剩余输入。显式 GPU 后端将错误返回给调用方。
- [恢复测试](../tests/batch.cpp) 覆盖 `device` 和 `terrain`，分别在初始化、第二批提交和收集时注入异常。对照 4,099 个输入的 CPU 筛选结果，检查已处理种子不会重复、`device` 的自定义火山回调每个种子仅执行一次、淘汰数与有序命中及出生点一致。测试也验证显式 `device` 和 `terrain` 保留错误。模拟失败没有重置真实显卡。

For long scans see the [current 103-profile policy](MATRIX.md) and use `--backend auto --batch-size 256 --stats`. Automatic mode reports a device failure and continues from the first unprocessed seed on the CPU. Explicit GPU modes propagate errors. The tests inject setup, submission and collection failures on both device and terrain paths without forcing a hardware reset. The CPU build remains standalone.

## 实现与一致性 / Implementation and validation

[陆块生成](../src/lakes.hlsl) 按列统计极区需要的抽签次数，让各列从对应的随机状态开始。裂谷两岸的移动按目标格反查来源，保留右岸读取左岸修改结果的顺序。被淘汰的尝试保留下一轮所需的水域状态、额外地块和随机状态。

[后续生成](../src/post.hlsl) 使用候选位图按原序遍历河源和转向，保留中途被排除的地块应消耗的随机数。自然奇观候选按原始格号分组，前缀和确定各线程的随机区间和评分位置。最高分唯一时直接取胜者，并列时复现脚本排序的交换顺序。未通过河流条件的地图整组跳过后续阶段。

Rift movement uses inverse tile mapping. Source and turn masks preserve river traversal order. Parallel wonder scoring assigns a deterministic RNG subsequence to each lane. Ties at the maximum use the original ordering algorithm. A rejected map can skip the remaining kernels as a group.

- GPU 构建通过 45 项测试，纯 CPU 构建通过 36 项。以 CPU 为参照，103 种组合共 3,605 张地图、14,431,200 格、62,825 个出生点，14 个阶段零差异。大洲与火山专项测试另覆盖 4,626 张地图、28,570,176 格。
- 另在无符号 32 位种子上限附近，开启秘密结社、天启和随机环境参数，对七种地图的 3,635 个输入比较有序结果与淘汰数，批量从 1 到 512，结果一致。本轮未启动游戏。

## GPU 阶段耗时 / Stage timings

Ryzen 7 7800X3D、RTX 3070、Windows Release，16 线程，批量 256。以[上一版并行大洲与火山](GPU-STAGES.md)为基准。每组从种子 100000 开始，2,048 个输入，秘密结社，帕依提提，交换前后版本的顺序各一次。表中为每输入种子 GPU 微秒数，上版 → 本版。时间戳覆盖地形到奇观放置的设备工作，包含重试。未计进程启动、最终传输和 CPU 后续处理。

| 地图 | 陆块 | 河流 | 奇观放置和记录打包 | GPU 合计 | 耗时下降 |
|---|---:|---:|---:|---:|---:|
| lakes tiny | 1.62 → 1.50 | 27.72 → 16.75 | 8.37 → 2.29 | 69.42 → 51.42 | 25.9% |
| lakes standard | 1.99 → 2.03 | 57.32 → 40.17 | 22.05 → 4.13 | 138.84 → 103.92 | 25.2% |
| continents standard | 71.81 → 54.62 | 35.66 → 19.89 | 11.06 → 4.27 | 179.48 → 141.33 | 21.3% |
| archipelago standard | 0.10 → 0.10 | 24.29 → 11.39 | 8.20 → 2.59 | 121.68 → 102.58 | 15.7% |
| pangaea standard | 3.49 → 3.74 | 41.48 → 26.41 | 10.63 → 3.29 | 108.78 → 86.34 | 20.6% |
| inland-sea standard | 0.11 → 0.11 | 40.04 → 17.78 | 54.51 → 6.93 | 148.20 → 78.74 | 46.9% |

## 整体吞吐 / End-to-end throughput

下表单位为种子/秒。关闭时间戳，每组 4,096 个输入，包含启动、设备初始化、命中地图的后续计算和 CSV 输出。CPU 一轮，两版 GPU 各两轮，交换顺序，按总输入数除以总耗时。每组核对完整 CSV 和分阶段淘汰数。默认目标帕依提提。

| 查询 | 纯 CPU | 上版 device | 本版 device | 相对上版 |
|---|---:|---:|---:|---:|
| lakes tiny | 4185 | 5223 | 5954 | +14% |
| lakes standard | 2347 | 3703 | 4495 | +21.4% |
| continents standard | 1870 | 3177 | 3778 | +18.9% |
| pangaea standard | 2674 | 4358 | 4954 | +13.7% |
| archipelago standard | 3402 | 3978 | 4621 | +16.2% |
| inland-sea standard | 2968 | 3992 | 5185 | +29.9% |
| continents standard · 奇观 20 + 河流 ≥430 | 1988 | 3325 | 3881 | +16.7% |
| mirror tiny | 4555 | 5531 | 6088 | +10.1% |
| continents standard · 无奇观条件 | 1358 | 2456 | 2574 | +4.8% |

### 连续批次测试 / Continuous batches

标准大陆、秘密结社、帕依提提，输入 100000 到 165536，共 65,537 张，含 256 个整批和一张尾批。16 线程 CPU 用时 35.29 秒，1,857 个种子/秒。`auto` 全程使用 `device`，用时 10.01 秒，6,546 个种子/秒，约为 CPU 的 3.52 倍。两边均命中 10,503 张，淘汰 55,034 张，输出文件逐字节一致。长批次摊薄了固定开销，不宜与上表短批次直接比较。

Across nine 4,096-input queries, throughput improved by 4.8–29.9% over the preceding full-device build. The 65,537-input Standard Continents run processed 6,546 seeds/s on auto and 1,857 on CPU. Both produced the same 10,503 ordered hits. Long-run numbers are specific to this hardware and query. Validation used the CPU reference and did not launch the game.

### 复现 / Reproduce

[分阶段计时](results/7800x3d-3070/timed-rivers.csv) · [短批次](results/7800x3d-3070/device-speed.csv) · [连续批次](results/7800x3d-3070/device-long.csv) · [测试脚本](device_compare.py)

```powershell
ctest --test-dir build-post -R 'device_|post_pipeline|resident_stages' --output-on-failure
python benchmarks/gpu_stages.py build-post/civseed.exe gpu-times.csv --count 2048 --repeat 2
python benchmarks/device_compare.py build-cpu-only/civseed.exe build-post/civseed.exe speed.csv
python benchmarks/device_compare.py build-cpu-only/civseed.exe build-post/civseed.exe long.csv --stress
```

有上一版的可执行文件时，前两个 Python 命令可加 `--baseline <exe>` 做交叉计时。基准脚本要求新输出文件名，以免覆盖历史记录。
