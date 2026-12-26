**[最新 CPU 刷图对照 / CPU search results](CPU-GEO.md) · [按提交复测 / Reproduction steps](CPU-REPRO.md)**

三轮使用同一批种子，按时间顺序为[山脊与大陆中心](CPU-RIDGES.md)、[普通刷图](CPU-HOT.md)、[大陆分区、湖泊与沿海低地](CPU-GEO.md)。每轮分别与前一个版本和 Civ6SeedLab-CPP 对照。[测试脚本](cpu_compare.py) · [原始计时](results/7800x3d-3070/)

**[与原版 Civ6 Seed Scout 的同机对照](SCOUT.zh-CN.md) · [Seed search compared with the original Scout](SCOUT.md)**

[区域条件与两层搜索 / Region filters and paired seeds](REGIONS.md) · [103 种地图与尺寸组合的性能和自动选择 / Backend matrix](MATRIX.md) · [GPU 加速与自动故障恢复](RECOVERY.md) · [GPU 分阶段计时与并行扩张](GPU-STAGES.md) · [GPU 大洲、火山与整批筛选](DEVICE.md) · [GPU 湖泊、地貌与奇观放置](PLACEMENT.md) · [大洲、火山与异步批量生成](ASYNC.md) · [GPU 河流与自然奇观候选筛选](POST.md) · [全地图 GPU 地形验证与性能](TERRAIN.md) · [大陆、盘古 GPU 地形与组合筛选](LANDMASS.md) · [千湖 GPU 地形与首轮筛选](RESIDENT.md) · [异步批处理与对照测试](PIPELINE.md) · [首版分阶段筛选引擎](BATCH.md)

以下为历史实验。复现旧版源码插桩或对照实验时，将此目录复制到 6847cb8 的源码树。

# CivSeedCPP 本机刷图基准

2026-12-25 · Windows x64 · Ryzen 7 7800X3D（8 核 16 线程）· 可用物理内存总量 31.1 GiB · RTX 3070 8 GB · LLVM-MinGW Clang 23.1.8 Release · v0.7.0（6847cb8）

**建议先用 16 个工作线程。** 换地图时，先消除自然奇观候选检查中的重复距离计算，再试批量 GPU 山脊。固定地图换领袖组合时，地形已复用，优先优化出生区域和选址。在此目录进行的实验都使用独立构建，正式 CLI 继续走原来的 CPU 路径。

## 原版每秒处理的种子数

|任务|地图与尺寸|1 线程|4|8|12|16|20|24|16 对 1|
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
|换地图|千湖 tiny|255|938|1,502|2,047|2,427|2,474|2,479|9.52×|
|换地图|大陆 standard|84|233|450|670|806|798|808|9.55×|
|换地图|盘古大陆 huge|72|200|383|571|663|697|698|9.15×|
|固定地图|千湖 tiny|1,050|2,757|4,646|6,553|8,957|10,203|10,490|8.53×|
|固定地图|大陆 standard|820|2,272|4,294|6,170|7,426|7,668|7,701|9.06×|
|固定地图|盘古大陆 huge|492|1,390|2,597|3,730|4,497|4,506|4,635|9.14×|

- [原始吞吐量](results/7800x3d-3070/scan.csv) 来自 6 组工作负载、11 档线程数、每档 3 轮。每组先预热 64 个种子，随机打乱每轮线程数顺序，取吞吐量中位数。计时包含进程启动、线程调度和有序 CSV 输出，校验在计时外。同组 33 次 CSV 的 SHA-256 一致。未隔离桌面负载，短测的小幅差距可能来自系统波动。
- 所有组开启秘密结社，玩家和城邦按默认配置随机分配，无额外距离或资源限制。不同脚本、尺寸和命中率同时变化，无法单独据此推断尺寸开销。
- `scan` 固定游戏种子 0，从地图种子 100000 开始。千湖 60×38、大陆 84×54、盘古大陆 106×66 分别有 97/1024、120/768、113/512 张图进入资源与出生点阶段。其余在帕依提提检查后淘汰。这里统计每秒筛过的输入数，不能当作每秒生成完整地图数。
- `scan-games` 分别固定含帕依提提的地图 1223、100011、100001，复用资源阶段快照。从 0 开始连续测 4096、3072、2048 个游戏种子，三组均输出了全部开局。每张固定地图只代表一个样本。

## 16 线程下耗时在哪里

[阶段计时](results/7800x3d-3070/phases.csv) 通过临时源码副本中的嵌套计时器取得。每组分别测 1、16 线程各一次，结果摘要均与原版一致。表中占比为所有工作线程在每个输入内的独占墙钟时间之和占总和的比例，含线程被抢占的时间，扣除了嵌套阶段。固定地图首次生成、任务调度和输出不在分母中。阶段占比用于定位热点，吞吐量以无计时器的版本为准。

|换地图|奇观候选|山脊|分形场初始化|河流|火山|
|---|---:|---:|---:|---:|---:|
|千湖|36.0%|18.4%|5.8%|8.8%|9.6%|
|大陆|54.9%|14.0%|2.6%|3.1%|2.6%|
|盘古大陆|62.8%|10.7%|1.2%|4.5%|3.7%|

|固定地图|城邦区域|主要文明区域|主要文明偏好与资源调整|快照复制|
|---|---:|---:|---:|---:|
|千湖|33.7%|17.9%|20.8%|1.1%|
|大陆|31.3%|17.3%|19.6%|2.4%|
|盘古大陆|33.3%|15.2%|15.2%|2.5%|

## CPU 实验

[实验脚本](experiment.py) 在单独目录同时引入两项变更。原来的 [wonders.cpp](../src/wonders.cpp) 对四种奇观反复遍历冰格并计算六边形距离。实验版从冰格做一次多源广度优先搜索，后续查表。[regions.cpp](../src/regions.cpp) 在城邦规划期间对每个地块复制并排序同一份出生点，实验版在进入循环前只排一次。

|任务|地图|同期原版 / 秒|实验版 / 秒|变化|
|---|---|---:|---:|---:|
|换地图|千湖|2,506|2,541|+1.4%，接近波动范围|
|换地图|大陆|779|1,352|+73.6%|
|换地图|盘古大陆|666|1,226|+83.9%|
|固定地图|千湖，长测|8,830|11,568|+31.0%|
|固定地图|大陆|7,421|8,699|+17.2%|
|固定地图|盘古大陆|4,580|5,451|+19.0%|

[交替对照](results/7800x3d-3070/ab.csv) 使用 16 线程，每版各 6 次，每轮交换先后顺序，取各自中位数。固定千湖短测的原版从 5,333 到 9,088 波动，表中改用[每轮 32,768 个游戏种子的长测](results/7800x3d-3070/long.csv)。所有对照输出逐字节一致，实验版通过 29 项 CTest，包括既有 103 个配置与 104 局实机摘要回归。本次没有启动游戏。

[优化后分阶段计时](results/7800x3d-3070/after.csv) 显示，大陆和盘古大陆的奇观候选占比降至 24.5% 和 34.2%，山脊占比变为 22.4% 和 18.4%。固定地图时城邦区域占比降至 17.2%～19.4%。换地图时两项变更同时生效，表中加速幅度为组合实测，不能全归于单一改动。

## GPU 山脊实测

[DirectCompute 原型](ridges_win.cpp) 使用 [整数着色器](ridges.hlsl)。只测极小千湖在五个初始分形场生成之后的两个 128×64 山脊场。CPU 负责不定长的板块重试，GPU 每格按列序直接跳到对应的 13 次随机调用。回读后在 CPU 恢复边界并重建高度直方图。

|每批地图数|CPU 微秒/图|GPU 全流程微秒/图|山脊加速|
|---:|---:|---:|---:|
|1|600.20|80.10|7.49×|
|8|148.49|22.94|6.47×|
|32|103.78|15.06|6.89×|
|64|102.38|14.13|7.24×|
|128|75.65|13.95|5.42×|
|256|104.16|13.63|7.64×|
|512|73.92|13.61|5.43×|

[原始 GPU 数据](results/7800x3d-3070/gpu.csv) 按整批记录微秒。每档使用从 100000 开始的前 N 个种子，2 次预热、11 次测量，表中用中位数除以批量。CPU 使用最多 16 个线程，不含创建线程及复制初始场。GPU 包含主机准备、上传、调度、同步回读与恢复，不含创建设备、编译着色器及缓冲区分配。每次核对两个含边界的完整高度场、1～99 分位高度与地图 RNG 结束状态，共覆盖 512 个不同种子，零差异。

512 图一批时，准备、传输及同步计算、恢复各约 1.21、3.94、8.36 微秒/图。恢复已占大头，下一步可将直方图与阈值计算留在显卡，或让 CPU 并行恢复。按千湖原版 18.38% 的占比，假设其余开销不变且无重叠，预估整条筛选路径加速为 `1 / (1 - 0.1838 + 0.1838 / 5.43) ≈ 1.18` 倍。整图 GPU 路径尚未接入，其他脚本的板块数、参数和重试次数也不同。

## 刷图工具的实现顺序

1. 先合入并持续回归 CPU 优化，保留纯 CPU 路径。把换图与固定图重抽分开统计，同时显示输入数、提前淘汰数和最终命中数。
2. 换图优先试 128～512 张一批的山脊任务。按脚本和参数分组，让 CPU 并行处理前后阶段，最终按种子顺序输出。把批量延迟、内存峰值与整条路径的吞吐量一起测量。
3. 其次试奇观候选掩码。普通脚本可按规则和地块并行判断，再按原地块顺序收集；选择、排名、放置、随机流和镜像特例留在 CPU。分形每层有同步依赖，原版仅占 1%～6%，适合与相邻阶段一并验证。
4. 固定图先研究复用主要文明分区，缓存键必须考虑陆地出生人数和地图状态。检查海洋出生、资源修改以及 RNG 后再复用。河流路径、按顺序放置资源和出生偏好暂留 CPU。

## Windows 复现

在仓库根目录使用 PowerShell、Python 3 和项目的 LLVM-MinGW 工具链。选择新的输出目录，脚本会拒绝覆盖已有 CSV 和临时源码。Python 只负责测试。GPU 部分需要支持 Direct3D 11 的显卡。

```powershell
. .\tools\bootstrap-win64.ps1
$d = "build-local-perf"
function Build-PerfTarget($source, $target, $tests = "OFF") {
    cmake -S $source -B $target -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ "-DBUILD_TESTING=$tests"
    if ($LASTEXITCODE) { throw "configure failed" }
    cmake --build $target -j 6
    if ($LASTEXITCODE) { throw "build failed" }
}
Build-PerfTarget . "$d/base"
$exe = "$d/base/civseed.exe"
python benchmarks/scan.py $exe "$d/scan.csv"
python benchmarks/instrument.py "$d/profile-src"
Build-PerfTarget "$d/profile-src" "$d/profile"
python benchmarks/phases.py "$d/profile/civseed.exe" "$d/scan.csv" "$d/phases.csv"

python benchmarks/experiment.py prepare "$d/ab-src"
Build-PerfTarget "$d/ab-src" "$d/ab" ON
ctest --test-dir "$d/ab" -j 4 --output-on-failure
python benchmarks/experiment.py compare $exe "$d/ab/civseed.exe" "$d/ab.csv"
python benchmarks/experiment.py compare $exe "$d/ab/civseed.exe" "$d/long.csv" --long-lakes
python benchmarks/instrument.py "$d/after-src" --source "$d/ab-src"
Build-PerfTarget "$d/after-src" "$d/after"
python benchmarks/phases.py "$d/after/civseed.exe" "$d/scan.csv" "$d/after.csv" --threads 16

clang++ -std=c++20 -O3 -DNDEBUG -static -Iinclude benchmarks/ridges_win.cpp "$d/base/libcivseed.a" -ld3d11 -ldxgi -ld3dcompiler_47 -o "$d/ridges.exe"
& "$d/ridges.exe" benchmarks/ridges.hlsl | Set-Content -Encoding ascii "$d/gpu.csv"
if ($LASTEXITCODE) { throw "GPU comparison failed" }
```

原版 CLI 的 SHA-256 为 `8dc695b8a3f68d0a11a29f40f727d637111d7aa9b045138a0d6e1b65cf66048d`。
