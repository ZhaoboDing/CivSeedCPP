# 首版批量筛选与 GPU 验证

下文记录同步 GPU 版本的测试结果。后续优化见[奇观候选、出生点缓存和异步流水线](PIPELINE.md)。

Windows x64，Ryzen 7 7800X3D，RTX 3070 8 GB，LLVM-MinGW Clang 23.1.8，Release。测试基于正式源码，未启动游戏。v0.7.0 指已发布的原版，当前源码增加了两个 CPU 优化、常驻工作线程、分阶段筛选和可选的 GPU 山脊计算。

## 对照方法

[测试程序](../tests/batch.cpp) 遍历 [104 条既有实机记录](../tests/live_profiles.txt) 中的 18 个脚本、103 种配置。第一组复用实机参考种子和秘密结社模式，第二组每条增加三个地图种子，使用随机地图参数、天启模式和标准资源。按两张一批测试，包括批尾仅一张的情况。GPU 测试强制使用硬件，回退不计通过。

- CPU 与 GPU 在 14 个阶段逐格比较地形、地貌、水体、区域、大洲、河流与流向、悬崖、沿海低地、资源与数量、改良设施。另比对玩家与城邦、出生点和两条随机流的状态与调用次数。
- 416 张地图、1,658,400 个地块、7,220 个出生点全部一致。另有 CTest 按历史实机摘要检查 CPU 输出。新增随机样本仅做 CPU/GPU 差异测试。
- 硬件版 33/33 项通过，关闭 DirectCompute 后 32/32 项通过。无 GPU 后端时，自动模式在 8192 个千湖种子上成功回退，强制 GPU 模式按预期报错。纯 CPU 版的导入表不含 D3D11、DXGI 或 D3DCompiler。
- 额外覆盖自定义奇观 ID、资源条件、提前退出、结果顺序、固定图分支、跨线程异常传播和非法参数。

## 吞吐量

全部使用 16 个工作线程、秘密结社和随机玩家。计时覆盖命令行启动、设备创建、着色器编译、主机与显卡之间的数据传输、筛选及 CSV 输出。每组随机交替跑三轮，表中为每秒输入种子数的中位数。每组所有 CSV 按 SHA-256 校验相同。桌面后台负载未隔离，短任务和小幅差异须留意波动。

### 换地图种子

游戏种子为 0，地图种子从 100000 开始，默认要求帕依提提。未命中的地图提前停止，单位为每秒筛选数。GPU 每批 256 张。

|地图|输入数|v0.7.0|当前 CPU|当前 GPU 混合|CPU 较旧版|
|---|---:|---:|---:|---:|---:|
|极小千湖|4,096|1,960|1,935|1,949|−1.3%|
|标准大陆|2,048|579|984|959|+69.9%|
|巨大盘古大陆|2,048|539|951|873|+76.5%|

[旧版对照数据](results/7800x3d-3070/batch/release.csv) 中，大陆和盘古大陆受益于一次性计算冰区排除范围。极小千湖的 CPU 短测没有观察到提升。

|地图|长测输入数|命中|当前 CPU|当前 GPU 混合|GPU 较 CPU|
|---|---:|---:|---:|---:|---:|
|极小千湖|12,288|1,271|1,967|2,090|+6.3%|
|标准大陆|6,144|1,008|1,064|1,125|+5.7%|
|巨大盘古大陆|6,144|1,335|958|941|−1.7%|

[长测数据](results/7800x3d-3070/batch/long.csv) 与[批量试跑](results/7800x3d-3070/batch/sweep.csv) 说明实际收益受批量、系统负载与脚本影响。试跑每档只测一次。自动模式按保守阈值选择路径，阈值是工程估计，其他硬件建议实测。显卡只计算终段山脊，CPU 仍负责前置重试、板块布局、随机流、结果恢复与所有后续地图阶段。批内同步读回会让工作线程等待。

### 固定地图换游戏种子

|固定地图|地图种子|输入数|v0.7.0|当前 CPU|强制 GPU|
|---|---:|---:|---:|---:|---:|
|极小千湖|1223|16,384|5,817|8,319|8,042|
|标准大陆|100011|8,192|6,415|7,257|5,846|
|巨大盘古大陆|100001|8,192|3,899|4,793|4,079|

[固定地图数据](results/7800x3d-3070/batch/fixed.csv) 从游戏种子 0 开始。城邦分区每轮只排序一次已有出生点。强制 GPU 只会计算第一张图的山脊，后续游戏种子复用快照，因此固定图自动使用 CPU。

### 多条件筛选

```powershell
.\build-batch\civseed.exe scan 100000 --count 4096 --map continents --size standard --mode secret-societies --threads 16 --stats --min-land 1540 --min-river-tiles 450 --min-resource 42=25 --max-distance 20 --backend auto
```

[组合条件数据](results/7800x3d-3070/batch/pipeline.csv) 中，4096 张图在基础地形淘汰 1499 张，河流淘汰 890 张，奇观淘汰 1424 张，出生点及资源条件淘汰 180 张，最终命中 103 张。纯 CPU 为 1395 个/秒，自动模式使用 GPU 为 1433 个/秒。两条路径全部六次输出相同。

## C++ 使用方式

```cpp
#include "civseed/scan.hpp"
#include <iostream>

int main() {
    civseed::Search q;
    q.first = 100000;
    q.count = 12288;
    q.threads = 16;
    q.backend = civseed::Backend::automatic;
    q.wonder = -1;
    q.filters.push_back({"starts", [](const civseed::World& w) {
        return w.starts[0] >= 0 && w.fresh(w.starts[0]);
    }});
    auto stats = civseed::scan_seeds(q, [](const civseed::Hit& h) {
        std::cout << h.seed << ',' << h.start << '\n';
    });
    std::cerr << stats.matched << " hits\n";
}
```

谓词按生成顺序调用，同阶段按注册顺序执行，返回 false 立即淘汰。谓词运行在工作线程中，避免持有地图引用或无锁修改共享状态。命中回调在调用线程按种子升序执行。没有 `goodies` 谓词时，筛选在出生点和资源调整完成后结束。固定图在首个自定义谓词与资源阶段中取较早的检查点，避免复用错误的玩家名单。

## 复现

从项目根目录运行，需安装 Python 以运行基准脚本。生成器自身不需要 Python。硬件测试需支持 Direct3D 11 的 Windows 电脑。基准 CSV 文件名必须尚未使用。

```powershell
. .\tools\bootstrap-win64.ps1
cmake -S . -B build-batch -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCIVSEED_D3D11=ON -DCIVSEED_TEST_GPU=ON
cmake --build build-batch -j 8
ctest --test-dir build-batch -j 5 --output-on-failure
cmake -S . -B build-cpu-only -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DCIVSEED_D3D11=OFF
cmake --build build-cpu-only -j 8
ctest --test-dir build-cpu-only -j 5 --output-on-failure
python benchmarks/end_to_end.py build-batch/civseed.exe build-batch/repeat-long.csv --scale 3
python benchmarks/end_to_end.py build-batch/civseed.exe build-batch/repeat-fixed.csv --fixed
```

如需和旧版本对照，可追加 `--release build-release-070/civseed.exe`。
