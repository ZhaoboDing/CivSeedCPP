# CivSeedCPP

[English](README.md) · **简体中文** · [验证记录](VALIDATION.md) · [MIT 许可](LICENSE)

用地图种子和游戏种子生成《文明 VI》风云变幻的首回合地图，或批量寻找出生在帕依提提旁的种子。独立 C++20 命令行工具和静态库支持自定义领袖、玩家人数、城邦数和秘密结社模式，输出包含资源、沿海低地和出生点的 JSON 地图或 CSV 筛选结果。运行时无需游戏、Python、Lua、游戏 DLL 或数据库。

| v0.9.0 | 覆盖范围 |
| --- | --- |
| 地图生成与筛选 | **18 种地图脚本，103 种地图和尺寸组合**，含仅限极小的镜像地图 |
| 批量搜索 | 支持 CPU 多线程和 DirectCompute 加速，GPU 可计算至自然奇观放置阶段，支持分阶段筛选和固定地图状态复用 |
| [GPU 实测](benchmarks/MATRIX.md) | `scan --backend auto` 覆盖全部 103 种组合。另对 26,471 张地图逐格核对，14 个阶段与 CPU 一致。 |
| [验证记录](VALIDATION.md) | 104 局实机首回合逐格对照通过，覆盖全部 103 种组合。另有 130 份 Python 离线对照通过 |

**原始 Python 项目**为 [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout)。感谢 bingyang1132 提供玩家抽取、地图生成流程和 MapDump 采集工具，为独立 C++ 实现和逐格验证提供了参考。

## 刷图能快多少？

### 纯 CPU 搜索（main）

在 Ryzen 7 7800X3D 上使用 16 线程筛选 4,096 个标准千湖地图种子，每图配 1 个游戏种子耗时 **0.650 秒**，每图配 32 个耗时 **0.665 秒**。除全量出生点外，筛选条件为蒸汽时代维多利亚紧邻帕依提提，且奇观一环至少有三格马。下表为五轮耗时中位数，包含启动和写入 CSV。

| 标准地图 | 搜索任务 | CivSeedCPP [77563b6](https://github.com/ZhaoboDing/CivSeedCPP/tree/77563b6a2b9cfee021455a6c0e472dbac2fcc3d6) | [Civ6SeedLab-CPP](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1) | 相对吞吐量 |
|---|---:|---:|---:|---:|
| 千湖 | 全量出生点 | 1.0665 秒 | 1.4574 秒 | 1.37× |
| 千湖 | 每图 1 局 | 0.6499 秒 | 0.8083 秒 | 1.24× |
| 千湖 | 每图 32 局 | 0.6649 秒 | 2.5474 秒 | 3.83× |
| 千湖 | 固定地图换 4,096 局 | 0.2205 秒 | 0.4243 秒 | 1.92× |
| 大陆 | 每图 1 局 | 0.7752 秒 | 1.0060 秒 | 1.30× |
| 大陆 | 每图 32 局 | 0.7951 秒 | 2.0039 秒 | 2.52× |

多数地图在更换游戏种子前就已被筛掉，因此千湖每图 32 局的耗时接近每图 1 局。大陆两组均为零命中。六组任务的输出与优化前逐字节一致。对比千湖全量出生点时，两项目在 4,096 张图中有 28 张坐标不同，优化前已存在这些差异。[六组计时与差异说明](benchmarks/CPU-GEO.md) · [复测步骤](benchmarks/CPU-REPRO.md)

要使用这三轮优化，请[从源码构建](#从源码构建和离线验收)，运行筛选时加上 `--backend cpu`。下方 v0.9.0 下载包尚未包含这些改动。

### 早期版本与 Seed Scout 的对照

在 Ryzen 7 7800X3D 上，用同一批 64 组标准千湖种子，寻找维多利亚紧邻帕依提提、奇观旁至少 3 格马且马铁合计至少 5 格的开局。原版 Seed Scout 开启 C 扩展后生成这批地图用了 **20.72 秒**，CivSeedCPP 筛完用了 **45.07 毫秒**，本组提速约 **460 倍**。小批量两边都用 CPU。另测 4,096 张地图各配 32 个游戏种子，RTX 3070 在 C++ 纯 CPU 基础上再提速 **1.73 倍**。

[查看 11 种需求的对照报告、原始计时、复现方法和大陆实机复核结果](benchmarks/SCOUT.zh-CN.md)。该测试早于上述三轮 CPU 优化，两层搜索需要比下方 v0.9.0 下载版更新的构建。

## Windows x64 下载

[GPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe) · [纯 CPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe) · [GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip) · [纯 CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip) · [SHA-256](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt) · [中英文更新说明](RELEASE_NOTES.md)

Windows x64 用户可以直接运行独立 EXE。GPU 版需要支持 Direct3D 11 功能级别 11_0 的显卡才能启用硬件加速。纯 CPU 版无需 Direct3D。两个 ZIP 内的程序都叫 `civseed.exe`，直接下载 EXE 时，请将下文的程序名替换为 `civseed-gpu.exe` 或 `civseed-cpu.exe`。

下载 Windows x64 压缩包，解压后在 `civseed.exe` 所在目录打开 PowerShell。使用 `.\civseed.exe --version` 可确认版本为 `CivSeedCPP 0.9.0`。 `generate`、`scan` 和 `scan-games` 共用地图参数，默认 `--map lakes --size tiny`。

```powershell
.\civseed.exe generate 12345 --game-seed 12344 --map continents --size standard --mode secret-societies --out continents.json
.\civseed.exe generate 77923 --game-seed 77922 --map archipelago --size small --players 5 --city-states 8 --leader LEADER_ALEXANDER --until resources --out islands.json
.\civseed.exe scan 12340 --count 14 --map continents --size small --game-seed 12344 --mode secret-societies --threads 2
```

## 地图与尺寸

以下 17 种风云变幻随机地图可选六种尺寸。也可传入[配置表](include/civseed/profile.hpp)中的完整脚本名，例如 `Continents_Islands.lua`。名称只用于选择 C++ 实现，运行时无需脚本文件。内海和倾斜轴不横向环绕。

`lakes` · `continents` · `pangaea` · `continents-islands` · `seven-seas` · `highlands` · `archipelago` · `inland-sea` · `fractal` · `island-plates` · `primordial` · `small-continents` · `splintered-fractal` · `terra` · `tilted-axis` · `wetlands` · `shuffle`

| 尺寸 | 宽 × 高 | 默认玩家 / 城邦 | 最多玩家 / 城邦 |
|---|---:|---:|---:|
| `duel` | 44 × 26 | 2 / 3 | 4 / 6 |
| `tiny` | 60 × 38 | 4 / 6 | 6 / 10 |
| `small` | 74 × 46 | 6 / 9 | 10 / 14 |
| `standard` | 84 × 54 | 8 / 12 | 14 / 18 |
| `large` | 96 × 60 | 10 / 15 | 16 / 22 |
| `huge` | 106 × 66 | 12 / 18 | 20 / 24 |

`--players` 含玩家 0，最低 2 人。`--city-states` 可为 0。`players` 命令也接受尺寸和人数。另有多人镜像地图 `--map mirror`，仅支持极小尺寸、2 至 4 位玩家、0 至 6 座城邦。镜像开局为 `--start 1`（命令行默认），标准开局为 `--start 2`。

**验证范围**　启用秘密结社，默认人数，随机领袖和城邦。共核对 [414,600 格、1,805 个出生点](VALIDATION.md)，27 个逐格字段全部一致。每种普通组合验证一对种子，镜像验证两对。当前范围为官方随机脚本，不含固定地球地图、真实出生地、场景和第三方模组。

## 快速开始

[GPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-gpu.exe) · [纯 CPU EXE](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/civseed-cpu.exe) · [GPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-gpu.zip) · [纯 CPU ZIP](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/CivSeedCPP-0.9.0-win64-cpu.zip) · [SHA-256](https://github.com/ZhaoboDing/CivSeedCPP/releases/download/v0.9.0/SHA256SUMS.txt) · [从源码构建](#从源码构建和离线验收)

解压 v0.9.0 的 Windows 包，在含 `civseed.exe` 的目录打开 PowerShell。下面的命令固定地图种子 1223，枚举游戏种子 0 到 13，寻找维多利亚出生点与帕依提提相邻、奇观旁至少有两格马的开局。

```powershell
.\civseed.exe scan-games 1223 --game-seed 0 --count 14 --leader victoria --threads 4 --max-distance 1 --min-horses 2
```

```csv
map_seed,game_seed,leader,start,x,y,distance,horses,iron
1223,5,victoria,1907,47,31,1,2,0
```

唯一命中的是游戏种子 **5**，出生点坐标为 **(47, 31)**。在游戏高级设置中填入两颗种子，选择蒸汽时代维多利亚，保留随机对手和城邦，并按下表设置地图。特别注意本工具默认采用**新世界、丰富资源、传奇开局**。

v0.6.1 的极小千湖已核对 15 局实机的 34,200 格和 150 个出生点。结果仅覆盖所列配置，其他地图脚本、尺寸、语言或模组组合可能有差异。详见[验证记录](VALIDATION.md)。

## 生成一张地图

在解压目录打开 PowerShell。使用源码构建时，将下方的 `.\civseed.exe` 改成 `.\build\civseed.exe`。

下面四条命令分别生成标准随机开局、秘密结社随机开局、指定蒸汽时代维多利亚的开局，以及单独查看玩家和城邦名单。

```powershell
.\civseed.exe lakes 1841189609 --game-seed 1841189608 --out random.json
.\civseed.exe lakes 490900610 --game-seed 490900609 --mode secret-societies --out secret.json
.\civseed.exe lakes 1223 --game-seed 5 --leader victoria --out victoria.json
.\civseed.exe players 5 --leader victoria
```

**默认根据游戏种子抽取玩家和城邦。** 在默认极小尺寸下，省略 `--leader` 时四位领袖全部随机。使用 `--leader victoria`、`--leader lincoln` 或[完整的 `LEADER_*` 标识符](src/player_data.inc)可以指定玩家 0，其他三位领袖和六座城邦仍由游戏种子决定。单独使用 `players` 时，位置参数是游戏种子，添加 `--count N` 后连续输出 N 行 JSON。

例如固定地图种子 1223、蒸汽时代维多利亚，游戏种子 5 时出生在地块 1907，坐标 (47, 31)。帕依提提覆盖 1786、1787、1847，最近一格与出生点相邻。奇观旁有两格马，没有相邻的铁。仅把游戏种子改为 1222，维多利亚改在地块 1555 出生，距离变为 10。两个案例均已与 Python 参考实现逐格核对。

| 项目 | 默认配置 |
| --- | --- |
| 地图 | XP2 Lakes，MAPSIZE_TINY，60 × 38，横向环绕 |
| 默认地图参数 | world_age=1，temperature=2，rainfall=2，sea_level=2，resources=3，start=3 |
| 规则 | 远古开局，默认关闭可选游戏模式，post_mods=none，city_state_defaults=config_db |
| 玩家 | 4 个主要文明，6 座活跃城邦，开启蛮族，未排除任何城邦 |
| 候选池 | 简体中文 zh_Hans_CN 顺序，50 个文明、76 位领袖、48 座城邦 |

地图种子必填，`--game-seed` 默认为 0。两种种子范围均为 −2147483648 到 4294967295，负数按 32 位无符号数解释。游戏种子影响名单、出生倾向、开局资源调整和村庄。地图种子、地图选项和模式相同时，资源初始分布可复用。语言、DLC 或模组改变候选池和规则后，结果可能不同。实机验证仅覆盖上述配置，详情见[验证记录](VALIDATION.md)。

如需复现 0.2 的固定测试名单，添加 `--roster fixed --resource-set ley-lines`。此模式仅支持林肯（默认）和蒸汽时代维多利亚，其他三位为马其顿、努比亚、高卢，城邦为 Akkad、Antananarivo、Antioch、Armagh、Auckland、Ayutthaya。此模式不使用游戏随机流。

## 随机地图参数和游戏模式

用实机样本复现亚历山大的平衡开局。以下命令仅开启秘密结社，最后一行应输出 `0,430`，表示玩家 0 在地块 430 出生。

```powershell
.\civseed.exe lakes 120 --game-seed 119 --leader LEADER_ALEXANDER --mode secret-societies --world-age 3 --resources 3 --start 1 --temperature 2 --rainfall 1 --sea-level 2 --detail mapdump --out alexander.json
$map = Get-Content -Raw .\alexander.json | ConvertFrom-Json
$map.starts[0] -join ','
```

下面的命令复现高卢实机样本。玩家 0 为安比奥里克斯，五项地图参数全部选随机，平衡开局，启用动荡时代和丧尸之围。

```powershell
.\civseed.exe lakes 52884706 --game-seed 52884705 --leader LEADER_AMBIORIX --mode "dramatic-ages,zombies" --world-age 4 --resources 4 --start 1 --temperature 4 --rainfall 4 --sea-level 4 --detail mapdump --out gaul.json
```

`generate`、`lakes`、`scan` 和 `scan-games` 均接受下表参数。镜像地图的 `--start` 取值见上文。选择 4 时程序在地图生成的对应阶段使用地图随机流抽样。JSON 保存输入配置，复现时保留 4，手填固定档位会改变随机数消耗。

| 参数 | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| `--world-age` | 新 | 标准 | 古老 | 随机 |
| `--temperature` | 炎热 | 标准 | 寒冷 | 随机 |
| `--rainfall` | 干旱 | 标准 | 潮湿 | 随机 |
| `--sea-level` | 低 | 标准 | 高 | 随机 |
| `--resources` | 稀少 | 标准 | 丰富 | 随机 |
| `--start` | 平衡 | 标准 | 传奇 | 不可选 |

`--mode` 默认值为 `standard`。启用多个模式时用英文逗号连接，组合名用引号括起。`secret-societies`（秘密结社）启用地脉，`apocalypse`（天启）调整火山数量。`zombies`（丧尸之围）、`dramatic-ages`（动荡时代）和 `heroes`（英雄与传奇）保留模式标记，本次样本中没有发现需要额外处理的初始地图变化。仅生成初始地图，未模拟后续模式事件。旧参数 `--resource-set standard` 或 `--resource-set ley-lines` 与 `--mode` 二选一。未逐一验证所有组合。

## 读取 JSON

省略 `--out` 会写到标准输出。文件路径必须未被使用。地块索引从 0 开始，`i = 60*y + x`，向北 y 递增。绘制北朝上的图时从 y=37 开始。地形、资源、地貌等编号对应参考环境中的规则表索引。

* `terrain` 表示当前地形。以草原 0、平原 3、沙漠 6、冻土 9、雪地 12 为基值，丘陵加 1，山脉加 2。海岸为 15，深海为 16。`plots` 保留最初的地块分类，后续山脉和奇观改动以 `terrain` 为准。
* `area` 和 `continent` 分别是区域和大陆编号。`feature` 包含地貌和奇观，帕依提提为 45。`coastal_lowland` 为实机沿海低地编号，−1 表示非低地，0、1、2 为三档低地。
* `river_w`、`river_nw`、`river_ne` 为三条边的河流标志，后缀 `_flow` 为相应流向。`cliff_w`、`cliff_nw`、`cliff_ne` 为悬崖标志。
* `mode` 标识开局模式。`resource_set` 标识资源表，`standard` 有 54 项，`ley-lines` 有 55 项。`resource` 与 `resource_count` 为资源及数量，马为 42，铁为 43，地脉为 54（仅秘密结社）。`improvement` 为改良设施，村庄为 9。无地貌、资源或改良设施时相应编号为 −1。
* `majors` 和 `minors` 依次列出文明和领袖，`ids` 给出玩家 ID。随机模式中 `hidden_city_state_slots` 是未启用的城邦槽位，没有出生点。`game_calls` 和 `game_state` 包含开局抽取，四位全随机消耗 104 次，指定玩家 0 消耗 102 次。
* `starts` 是按玩家 ID 排序的 `[玩家 ID, 地块索引]` 列表。`calls`、`next_state` 和 `game_calls`、`game_state` 是两条随机流的累计次数和当前状态。

## 批量筛选

两个版本默认使用 CPU。GPU 版可通过 `--backend auto` 自动选择后端。

```powershell
.\civseed.exe scan 100000 --count 12288 --map lakes --size tiny --threads 16 --backend auto --batch-size 256 --mode secret-societies --stats
.\civseed.exe scan 100000 --count 1000 --map continents --size standard --wonder none --min-land 1200 --min-river-tiles 80 --min-resource 42=5 --min-resource 43=3 --threads 16 --stats
```

- 默认 `--backend cpu`。原生 Windows DirectCompute 构建的 `scan --backend terrain` 覆盖全部 103 种有效组合。17 种随机地图各支持六种尺寸，镜像地图只支持极小尺寸，需指定 `--start 1` 或 `--start 2`。GPU 负责分形场、陆块重试、岛屿叠加、山脊、气候、浅海扩展、镜像和地形筛选，只回传通过筛选的地图格子。CPU 恢复区域信息并继续生成后续内容，包括资源和出生点。详见[验证范围与实测性能](benchmarks/TERRAIN.md)。
- `--backend gpu` 在上述换图任务中使用完整地形路径。固定地图重抽或仅含山脊内核的构建使用山脊路径。`--backend ridges` 可以强制只在 GPU 计算终段山脊。显式选择这些 GPU 后端时设备不可用会报错。
- 大批量刷图建议使用 `--backend auto --batch-size 256 --stats`。原生 Windows GPU 版在总量至少 4,096、批量 256～512 时，按 [103 种组合的实测结果](benchmarks/MATRIX.md)选择后端。多数使用 `device`，在 GPU 上完成到自然奇观放置的计算。多线程奇观搜索中，部分较小地图使用 `terrain` 或 CPU。策略根据 Ryzen 7 7800X3D 和 RTX 3070 的测试制定，实际路径看 `device_maps`、`terrain_maps` 和 `gpu_maps`。
- 自动模式下，固定地图重抽、总量少于 4,096 或批量小于 128 的任务使用 CPU。批量 128～255 沿用[原地形和山脊策略](benchmarks/TERRAIN.md)。批量范围 1～512，默认 256。自动模式在设备初始化、提交或读回失败时报告错误，从首个未处理种子开始用 CPU 续跑。详见[故障恢复测试](benchmarks/RECOVERY.md)。
- `--wonder` 默认 `paititi`，也支持自然奇观特征 ID（6～29、36～45）。`none` 取消奇观条件，距离列为 −1，相邻马和铁列为 0，此时不能设置奇观距离或相邻资源门槛。
- `--min-land` 统计基础地形阶段的陆地格数，`--min-river-tiles` 统计河流阶段临河格数。`--min-resource ID=数量` 统计出生点调整后的全图资源格数，可重复指定。各条件取交集。`--stats` 将输入数、命中数、GPU 处理的地图数和各阶段淘汰数写入标准错误，CSV 仍按种子升序输出。
- [C++ API](include/civseed/scan.hpp) 支持在全部 14 个阶段注册只读谓词。筛选在多个工作线程并发运行，回调需要线程安全。固定地图会复用资源阶段或首个更早的谓词阶段，保证每次检查都能看到该局玩家名单。详见[C++ 示例](benchmarks/BATCH.md)和[异步流水线报告](benchmarks/PIPELINE.md)。

筛选器逐格预计算自然奇观候选资格，按原顺序放置奇观。固定地图复用资源检查点时，按是否占用海洋出生位分别缓存主要文明分区、初选位置以及初选后的资源和随机数状态。每局仍独立处理领袖偏好和城邦选址。GPU 计算与相邻批次的 CPU 工作并行，最多保留两批处理中地图。内存有限时可调低 `--batch-size`。

### GPU 地形组合筛选

以下示例使用 GPU 版，纯 CPU 版可将 `--backend terrain` 改为 `--backend cpu`。

```powershell
.\civseed.exe scan 100000 --count 4096 --map shuffle --size standard --mode secret-societies --min-land 907 --min-hills 181 --min-mountains 22 --min-terrain 4=45 --backend terrain --threads 16 --stats
.\civseed.exe scan 100000 --count 8192 --map lakes --size tiny --mode secret-societies --min-land 1995 --backend terrain --threads 16 --stats
.\civseed.exe scan 100000 --count 4096 --map continents --size standard --mode secret-societies --min-land 1587 --min-hills 317 --min-mountains 58 --min-terrain 15=635 --min-terrain 4=86 --backend terrain --threads 16 --stats
```

所有地形门槛都在 `base` 阶段统计，早于火山和奇观放置。大陆示例要求至少 1587 格陆地、317 格丘陵、58 格山脉、635 格海岸和 86 格平原丘陵。平原丘陵同时计入陆地、丘陵和平原丘陵。`--min-terrain ID=数量` 支持 0～16 的地形编号，同一编号重复指定时取最大值。纯 CPU 和 `scan-games` 也支持相同条件。

`terrain_maps` 为进入 GPU 地形流程的种子总数，`gpu_rejected` 为显卡提前淘汰数。`upload_bytes` 与 `readback_bytes` 统计批次有效载荷，不含设备初始化。若注册了更早的 `plots` 自定义回调，所有地图都需先由回调检查，地形门槛改由 CPU 检查。

### 实验性 GPU 河流与奇观筛选

原生 Windows DirectCompute 版的 `scan` 提供三种河流与奇观候选筛选模式，均先使用 `terrain` 生成地形。`rivers` 在显卡上生成河流并检查临河格数。`candidates` 在显卡上为 34 种自然奇观计算有序候选列表，目标奇观没有候选位置时直接淘汰。`pipeline` 同时启用这两项。镜像地图用 `pipeline` 时在显卡上生成河流，四个中心位置仍由 CPU 检查，不能单独选择 `candidates`。

```powershell
.\civseed.exe scan 100000 --count 4096 --map continents --size standard --mode secret-societies --min-river-tiles 430 --wonder 20 --backend pipeline --threads 16 --stats
```

有候选位置不代表一定会生成该奇观。以上三种模式由 CPU 负责最终放置与核对、资源和出生点计算。自定义 `wonders` 回调需要观察已放置的地图，因此会关闭候选阶段的提前淘汰。`river_maps` 和 `candidate_maps` 是各阶段送入显卡的地图数，`river_rejected` 和 `candidate_rejected` 是显卡直接淘汰的数量，已计入各阶段总淘汰数。`post_upload` 和 `post_readback` 分别统计新增的上传和回读字节数。

CPU 复用大洲边界队列，并在放置火山时标记周围禁放区。`pipeline` 让两套显存缓冲区交替保存地形，河流和奇观候选阶段复用其中的数据，只上传必要的修改。批次足够大时，CPU 与 GPU 交错处理前后两段。这些后端需手动启用。详见[前三种模式的性能实测](benchmarks/ASYNC.md)。纯 CPU 版将示例的 `pipeline` 改为 `cpu` 即可。固定地图重抽游戏种子时，`scan-games` 也可使用相同门槛。

### 从河流到自然奇观放置都留在显存中

`scan --backend resident` 支持全部 103 种地图与尺寸组合，包括极小镜像。CPU 完成大洲与火山后，GPU 连续生成河流、湖泊、泛滥平原、冰层、植被和礁石，计算自然奇观候选并完成最终放置。上述阶段间无需回传地图。搜索指定奇观时，显卡可直接淘汰未生成该奇观的地图。CPU 恢复幸存地图，更新区域和悬崖，再继续生成资源与出生点。

```powershell
.\civseed.exe scan 100000 --map lakes --size tiny --mode secret-societies --count 4096 --threads 16 --backend resident --batch-size 256 --stats
```

`feature_maps` 是进入湖泊和地貌阶段的地图数，`placement_maps` 是进入奇观放置阶段的地图数。`placement_rejected` 是有候选但未生成目标奇观的地图数，已计入 `rejected_wonders`。若注册了从河流至奇观阶段的自定义回调，显卡会关闭奇观提前淘汰以保证回调顺序。该后端需手动选择。本机 4 线程实测九组查询均以 `resident` 最快。16 线程下，极小和标准千湖由 `resident` 领先，其他七组以 `terrain` 最快。详见[一致性验证和刷图实测](benchmarks/PLACEMENT.md)。

### 在 GPU 上划分大洲和生成火山

`scan --backend device` 覆盖全部 103 种地图与尺寸组合。基础地形、大洲、火山、河流、湖泊、地貌和自然奇观放置共享显存，只有通过筛选的地图才回传逐格数据。CPU 负责解析配置、管理地块生成的重试批次、恢复包括悬崖在内的详细状态，随后生成资源和出生点。该模式需要启用 GPU 的构建，纯 CPU 版无需显卡运行库。详见[最新性能与故障恢复测试](benchmarks/RECOVERY.md)。

```powershell
.\civseed.exe scan 100000 --map continents --size standard --count 4096 --threads 16 --batch-size 256 --mode secret-societies --min-river-tiles 430 --wonder 20 --backend device --stats
```

`post_upload=0` 表示没有中间地图上传。比较不同后端的回传量时要合计 `readback_bytes` 与 `post_readback`。如果大部分地图都要保留，CPU 需要同时恢复基础地形与后续修改，回传量可能上升。大洲和火山并行化后，本机 7800X3D 与 RTX 3070 上的 9 组 16 线程刷图测试中，`device` 比 `resident` 快 5% 至 43%。详见[首轮 GPU 分阶段计时与刷图实测](benchmarks/GPU-STAGES.md)及[原版流水线说明](benchmarks/DEVICE.md)。设置 `CIVSEED_GPU_TIMING=1` 可查看各 GPU 阶段累计微秒数。

### 两层搜索与区域条件（开发版）

以下参数需要从当前源码构建。v0.9.0 下载版可使用 `scan-games` 复核单张地图。

```powershell
.\civseed.exe scan 0 --count 1000000 --game-seed 0 --games 128 --leader victoria --map lakes --size tiny --world-age 1 --resources 3 --start 3 --max-distance 1 --region wonder:1:resource:42=5 --backend auto --threads 16 --stats
```

`--count` 是地图数量，`--games` 是每张地图的连续游戏种子数，默认 1。示例搜索极小千湖，指定蒸汽时代维多利亚，要求她出生在帕依提提旁，且奇观旁至少有五格马。地图种子 **760219**、游戏种子 **1** 在这个配置下命中。结果按地图种子、游戏种子升序输出。

`--region 中心:半径:类别:编号=下限` 可以重复设置，所有条件须同时满足。中心为 `wonder`（目标奇观全部地块）或 `start`（玩家 0），半径从 1 开始，包含范围内各圈，排除中心并去重。类别为 `resource`、`terrain` 或 `feature`。例如 `--region start:2:terrain:0=3` 要求出生点两环内至少有三格平坦草原。马和铁编号为 42、43。`--min-horses 5` 与示例中的区域条件等价。

程序在 GPU 上检查地块容量，再由 CPU 计算资源及可能的出生区域。传奇和平衡开局可能补马，最终以分配出生点后的资源为准。加 `--no-prune` 可关闭区域提前淘汰做差异对照。详见[筛选规则与实测](benchmarks/REGIONS.md)。

### 帕依提提示例

```powershell
.\civseed.exe scan 0 --count 10000 --leader victoria --threads 8 --max-distance 4 --min-horses 1 --min-iron 1 --out hits.csv
```

从给定地图种子起连续枚举 `--count` 张。默认返回含帕依提提的地图，按种子升序输出 CSV。距离按玩家 0 出生点到最近一格奇观的六边形步数计算。相邻马、铁按所有奇观格的相邻地块去重，均为下限。省略三个筛选项即不限制。默认单线程，支持 1 到 256 个工作线程。

程序在奇观放置后淘汰没有帕依提提的种子。保留的地图继续生成至出生点阶段，再统计最终资源，避免遗漏传奇开局追加的资源。结果分批输出，内存不随种子总数累积。

若要固定一张地图，只枚举游戏种子，可用以下命令。

```powershell
.\civseed.exe scan-games 1223 --game-seed 0 --count 14 --leader victoria --threads 4 --max-distance 1 --min-horses 2
```

上述命令返回游戏种子 5。另加 `--mode secret-societies --min-iron 1` 可复现旧结果 0、2、9、12。`scan-games` 复用分配出生点前的地图和地图随机状态，每个游戏种子独立抽取名单、放置玩家与城邦并调整资源，然后应用筛选条件。`scan` 改变地图种子，默认使用同一个游戏种子。两条命令使用相同的筛选参数。

## 阶段和调试

```powershell
.\civseed.exe lakes 1223 --leader victoria --until resources --out before.json
.\civseed.exe lakes 1223 --leader victoria --trace draws.tsv --out after.json
.\civseed.exe lakes-prefix 2040225286 --out prefix.json
```

`--until` 可选阶段按顺序为 `plots`、`base`、`continents`、`volcanoes`、`rivers`、`lakes`、`features`、`cliffs`、`wonders`、`fissures`、`lowlands`、`resources`、`starts`、`goodies`。默认运行到最后。TSV 每行记录随机流、序号、阶段、标签、原始上限、低 16 位上限、抽样值和抽样后状态。关闭跟踪时不保存记录。`lakes-prefix` 可单独导出前五层 `heights[layer][y][x]`。

对最终地图添加 `--detail mapdump` 可导出河流穿越数、通行性、肥力、丘陵、山脉、水域、湖泊、自然奇观和沿海陆地标记。该选项不改变随机流，不读取游戏文件。实机数据的采集与比较命令见[实机对照](VALIDATION.md#风云变幻全尺寸实机对照)。

## 从 C++ 调用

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

将这段代码保存为 `example.cpp`，在引用本项目的 CMake 工程中使用以下配置。两行输出应为 `5 1907` 和 `1222 1555`。

```cmake
add_subdirectory(CivSeedCPP)
add_executable(example example.cpp)
target_link_libraries(example PRIVATE civseed)
if(MINGW)
    target_link_options(example PRIVATE -static)
endif()
```

链接 CMake 目标 `civseed`。`World::generate` 的 `PlayerSetup` 重载末尾依次接收资源表和 `MapOptions`。资源表为 `ResourceSet::standard` 或 `ResourceSet::secret_societies`（兼容别名 `ResourceSet::ley_lines`），对应筛选接口的 `Search::resource_set`。`MapOptions` 对应 `Search::options`，使用 `apocalypse=true` 开启天启。分配初始资源之后的检查点会保留所选资源表和地图设置。可用 `advance()` 推进单个阶段。在出生点分配前可复制状态并调用 `reroll()`。该方法只重置游戏随机流并解析名单，不推进地图随机流。每份副本的网格和随机状态独立，可选跟踪器指针由调用者管理。并行任务应各自持有跟踪器或关闭跟踪。各类地块属性使用独立的连续数组，CPU 任务按种子划分。使用 `Search::min_land`、`min_hills`、`min_mountains` 和 `min_terrain[id]` 在所选后端筛选基础地形。

## 从源码构建和离线验收

需要 CMake 3.20+ 和 C++20 编译器。在仓库根目录运行以下 Windows x64 命令。辅助脚本首次运行把固定版本的 CMake、Ninja、LLVM-MinGW 下载到项目内的 `.tools`，校验 SHA-256 后解压。只在当前 PowerShell 进程设置 PATH。已有相应工具时可跳过第一行。

```powershell
. .\tools\bootstrap-win64.ps1
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

配置 CMake 时加上 `-DCIVSEED_D3D11=OFF` 即可构建纯 CPU 版。原生 Windows 构建可用 `-DCIVSEED_D3D11=ON -DCIVSEED_TEST_GPU=ON` 启用显卡差异测试。

x64 构建在运行时检测 AVX2，用于分形场细化、山脊、大陆边界和较长列表的洗牌。CPU 不支持时自动回退，也可在构建时指定 `-DCIVSEED_AVX2=OFF`。逐次跟踪随机数时，分形场与山脊使用标量路径。最新数据见[大陆分区、湖泊与低地复测](benchmarks/CPU-GEO.md)。此前两轮分别记录了[普通刷图各阶段耗时](benchmarks/CPU-HOT.md)和[山脊与分区的独立测试](benchmarks/CPU-RIDGES.md)。

也可使用 Visual Studio 2022 的 C++ 工具，使用独立构建目录。

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure
.\build-msvc\Release\civseed.exe --help
```

CTest 可离线检查分形、整图摘要、本轮 104 局和早期 15 局实机 MapDump 摘要、检查点复用、并行筛选和非法参数。仅需库和命令行时，配置时添加 `-DBUILD_TESTING=OFF`。

## 许可与致谢

CivSeedCPP 采用 [MIT 许可](LICENSE)，保留原 Python 项目 [bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout) 的版权声明。开发时使用其本地修改版进行差异测试。游戏文件、原始日志、数据库和存档均未随项目分发。独立构建和运行无需测试脚本。

感谢 legengen 的 [Civ6SeedLab-CPP](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1) 提供山脊生成、大陆分区和邻格处理的优化思路。相关文件与版权说明见[第三方说明](THIRD_PARTY_NOTICES.md#civ6seedlab-cpp)。

本项目为非官方社区工具，与 Firaxis Games、2K 或 Take-Two Interactive 无隶属或背书关系。
