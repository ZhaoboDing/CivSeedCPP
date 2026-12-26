# 复测三轮 CPU 搜索 / Reproduce the CPU searches

从包含下列提交的完整 Git 仓库根目录运行 PowerShell 命令。需要 Windows x64、Git、tar 和 Python 3.9+。首次使用可运行下方的工具链脚本安装 CMake、Ninja 与 LLVM-MinGW。例子把每个 Git 快照解压到独立目录，保留当前工作区。报告使用 Ryzen 7 7800X3D、16 线程、Clang 23.1.8、Release、纯 CPU 和默认的 AVX2 运行时检测。

Run the PowerShell blocks from a full clone on Windows x64 with Git, tar and Python 3.9+. The first command sets up CMake, Ninja and LLVM-MinGW. Each build uses a separate Git archive. The original runs used a Ryzen 7 7800X3D, 16 threads, Clang 23.1.8, Release, CPU only and runtime AVX2 detection.

| 版本 / Build | Git | 报告 / Report | 五轮数据 / Raw timings |
|---|---|---|---|
| 基线 / Baseline | [3e7a7bf](https://github.com/ZhaoboDing/CivSeedCPP/tree/3e7a7bf058db09b1146e67bb519e909474ace083) | — | — |
| 山脊与大陆中心 / Ridges and centers | [90f7c4e](https://github.com/ZhaoboDing/CivSeedCPP/tree/90f7c4e1d417e89474ec387f2345dd45acd9a6a8) | [第一轮](CPU-RIDGES.md) | [cpu-ridges.csv](results/7800x3d-3070/cpu-ridges.csv) |
| 普通刷图 / Full scans | [e26b28f](https://github.com/ZhaoboDing/CivSeedCPP/tree/e26b28f9afdb7970e28a87a81c6f693e8aedcb16) | [第二轮](CPU-HOT.md) | [cpu-hot.csv](results/7800x3d-3070/cpu-hot.csv) |
| 大陆分区、湖泊与低地 / Continents, lakes and lowlands | [77563b6](https://github.com/ZhaoboDing/CivSeedCPP/tree/77563b6a2b9cfee021455a6c0e472dbac2fcc3d6) | [第三轮](CPU-GEO.md) | [cpu-geo.csv](results/7800x3d-3070/cpu-geo.csv) |

## 构建 / Build

只复测第三轮时，可将 `$revisions` 缩减为末两项。可执行文件放在 `build-cpu/<短提交号>` 下。每次从空目录开始。

For the last comparison alone, keep the final two entries in `$revisions`. Start with a fresh `build-cpu` directory.

```powershell
. .\tools\bootstrap-win64.ps1
$ErrorActionPreference = "Stop"
$revisions = @(
    "3e7a7bf058db09b1146e67bb519e909474ace083"
    "90f7c4e1d417e89474ec387f2345dd45acd9a6a8"
    "e26b28f9afdb7970e28a87a81c6f693e8aedcb16"
    "77563b6a2b9cfee021455a6c0e472dbac2fcc3d6"
)
New-Item -ItemType Directory -Path build-cpu | Out-Null
foreach ($rev in $revisions) {
    $id = $rev.Substring(0,7)
    $src = "build-cpu/src-$id"
    $build = "build-cpu/$id"
    New-Item -ItemType Directory -Path $src | Out-Null
    git archive --format=tar -o "$src.tar" $rev
    if ($LASTEXITCODE) { throw "git archive failed for $id" }
    tar -xf "$src.tar" -C $src
    if ($LASTEXITCODE) { throw "tar failed for $id" }
    cmake -S $src -B $build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DCIVSEED_D3D11=OFF
    if ($LASTEXITCODE) { throw "CMake configuration failed for $id" }
    cmake --build $build
    if ($LASTEXITCODE) { throw "Build failed for $id" }
    ctest --test-dir $build --output-on-failure
    if ($LASTEXITCODE) { throw "CTest failed for $id" }
}
```

同一工具链构建 [Civ6SeedLab-CPP v0.4.0](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1)。额外编译参数为 Clang 补齐三个标准头文件。

Build SeedLab with the same toolchain. The extra compiler flags include three standard headers for Clang.

```powershell
git clone https://github.com/legengen/Civ6SeedLab-CPP.git build-cpu/seedlab
if ($LASTEXITCODE) { throw "SeedLab clone failed" }
git -C build-cpu/seedlab checkout --detach 17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1
if ($LASTEXITCODE) { throw "SeedLab checkout failed" }
cmake -S build-cpu/seedlab -B build-cpu/lab -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF "-DCMAKE_CXX_FLAGS=-include exception -include algorithm -include mutex"
if ($LASTEXITCODE) { throw "SeedLab configuration failed" }
cmake --build build-cpu/lab --target seedlab
if ($LASTEXITCODE) { throw "SeedLab build failed" }
```

## 六组搜索 / Six searches

每条命令对比相邻两个版本的 CivSeedCPP 和 SeedLab。默认每项测五次，轮换运行顺序，取墙钟耗时中位数。计时包括进程启动、生成、筛选、写 CSV 和退出。脚本在计时后校验输出。可加 `--rounds 1` 快速核对，重跑时使用新的 CSV 路径。

Each command compares two consecutive builds and SeedLab. The [script](cpu_compare.py) rotates the order and reports median wall time over five runs. Timing includes startup, generation, filtering, CSV output and exit. Output checks run separately. Use `--rounds 1` for a quick check and choose a new CSV path on each invocation.

```powershell
python benchmarks/cpu_compare.py build-cpu/3e7a7bf/civseed.exe build-cpu/90f7c4e/civseed.exe build-cpu/lab/seedlab.exe build-cpu/ridges.csv
python benchmarks/cpu_compare.py build-cpu/90f7c4e/civseed.exe build-cpu/e26b28f/civseed.exe build-cpu/lab/seedlab.exe build-cpu/hot.csv
python benchmarks/cpu_compare.py build-cpu/e26b28f/civseed.exe build-cpu/77563b6/civseed.exe build-cpu/lab/seedlab.exe build-cpu/geo.csv
```

- 千湖与大陆均使用地图种子 344960–349055，每图配游戏种子 1 或 1–32。另测千湖全量出生点和固定千湖地图 345002 配游戏种子 1–4096。[参数与筛选条件](CPU-GEO.md#同一批种子刷图)。
- 脚本检查每个程序多次输出是否稳定，并核对两个 CivSeedCPP 版本的 CSV 摘要。对 SeedLab 的五组筛选结果，比较种子对、玩家坐标、距离和马数。千湖全量出生点只报告差异数，原始基线与 SeedLab 相差 28 张。
- 这些命令复测完整搜索。分阶段插桩、[千湖单局十轮补测](results/7800x3d-3070/cpu-hot-single.csv)和 9,840 张地图的逐阶段对照来自独立实验。文档另提供[大陆和火山阶段核对命令](CPU-RIDGES.md#复测)。

The four main cases use map seeds 344960–349055 on Standard Lakes and Continents with game seed 1 or 1–32. Two extra cases cover unfiltered Lakes starts and map 345002 with game seeds 1–4096. The script checks repeatability and matching CivSeedCPP CSV digests. For filtered runs it compares seed pairs, coordinates, distance and horse counts against SeedLab. It reports unfiltered differences separately (28 maps at baseline). Stage profiling, the ten-run Lakes check and the 9,840-map comparison were separate experiments.
