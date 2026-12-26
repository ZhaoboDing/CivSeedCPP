# 全地图刷图测试 / All-profile scan benchmarks

在 Ryzen 7 7800X3D 和 RTX 3070 上，`auto` 扫完主测试的 421,991 个输入用时 **94.07 秒**，纯 CPU 为 **188.80 秒**。全部 103 种有效组合都对照了相同种子和配置下的 CPU 输出。五种运行方式各命中 60,242 张，有序 CSV 和每个阶段的淘汰数一致。没有异常退出、超时或意外回退。

On a Ryzen 7 7800X3D and RTX 3070, `auto` processed the main set of 421,991 inputs in **94.07 s** vs **188.80 s** on CPU. All 103 supported profiles produced identical ordered hits and stage rejection counts across five runs per profile. Each mode returned 60,242 hits. No timeouts, crashes or unexpected fallback occurred.

| 后端 / Backend | 秒 / Seconds | 种子每秒 / Seeds per second |
|---|---:|---:|
| cpu | 188.80 | 2,235 |
| terrain | 128.29 | 3,289 |
| resident | 122.71 | 3,439 |
| device | 99.29 | 4,250 |
| auto | 94.07 | 4,486 |

`auto` 实际选择了 94 组全显存、7 组 GPU 地形、2 组纯 CPU。逐组比较，100 组快于独立 CPU 版，决斗内海基本持平，两组高地都走 CPU 且略慢。各模式独立计时，不能把相对全显存版的全部差距归因于选路。用同一组显式后端时间分别套用新旧规则，估算总用时从 168.53 秒降至 98.30 秒，降幅约 41.7%。旧规则的时间是估算值。

Auto picked device for 94 profiles, terrain for seven and CPU for two. It beat the standalone CPU build in 100 profiles. Duel Inland Sea was essentially tied and both CPU-routed Highlands runs were slightly slower. Separate timings include run-to-run noise. Applying both policies to the same explicit backend measurements gives **168.53 s estimated for the previous rules and 98.30 s for the new rules**. The measured advantage over always using device is smaller when comparing the same timing samples.

### 各尺寸吞吐量中位数 / Median seeds per second by size

| Size | Profiles | CPU | Terrain | Resident | Device | Auto |
|---|---:|---:|---:|---:|---:|---:|
| Duel | 17 | 4,178 | 6,503 | 6,621 | 6,906 | 7,143 |
| Tiny | 18 | 3,586 | 4,959 | 5,358 | 5,817 | 6,062 |
| Small | 17 | 2,915 | 3,964 | 4,366 | 5,129 | 5,464 |
| Standard | 17 | 2,353 | 3,147 | 3,177 | 4,537 | 4,680 |
| Large | 17 | 1,888 | 2,634 | 2,583 | 4,025 | 4,290 |
| Huge | 17 | 1,597 | 2,255 | 2,252 | 3,412 | 3,729 |

## 自动选择 / Automatic routing

- 原生 Windows GPU 版、地图种子扫描、至少 4,096 个输入且每批 256～512 张时，默认用 `device`。GPU 完成基础地形到自然奇观放置，CPU 继续资源、出生点等阶段。显式指定的后端不受这套规则影响。
- 对至少 16 线程、有奇观目标且没有地形、河流门槛或自定义阶段谓词的任务，按下面的例外处理。低线程数时，地形回传后的 CPU 工作会拖慢吞吐量。4 线程抽测的 11 组中，全部是 `device` 领先。
- 固定地图重抽、总量低于 4,096、批量低于 128 或纯 CPU 构建选 CPU。批量 128～255 保留旧规则。仅支持山脊着色器的构建沿用原有范围。
- 这是固定策略。校准使用帕依提提，批量 256，测试了 4 和 16 线程。其他硬件、线程数、批量和筛选条件可能改变排名。接近的结果会受进程启动和机器负载影响。建议用自己的参数对照显式后端。

Native Windows GPU builds prefer `device` at 4,096+ map seeds with batches of 256–512. GPU generation runs through wonder placement. The CPU continues through resources and starts. The exceptions below apply to wonder searches with at least 16 workers and no terrain minima, river minimum or custom predicates. All 11 four-worker spot checks favored `device`. This static policy extrapolates from Paititi, batches of 256 and two thread counts. Other hardware and queries can change the rankings. CPU-only builds, fixed-map rerolls, counts below 4,096 and batches below 128 use CPU. Batches of 128–255 retain the earlier policy.

| Map | Size | Inputs | Backend |
|---|---|---:|---|
| highlands | duel | 4,096–16,383 | cpu |
| highlands | tiny | 4,096–8,191 | cpu |
| tilted-axis | duel, tiny, small | ≥4,096 | terrain |
| mirror | tiny | ≥4,096 | terrain |
| continents, terra, wetlands | duel | ≥4,096 | terrain |

决斗高地 8,193 张时 CPU 与全显存版分别为 15,362 和 13,205 种子/秒。16,385 张时变为 14,555 和 21,934。极小高地在 8,193 张时已从 CPU 占优转为全显存版领先。切换门槛取复测胜出的相邻整批边界，没有逐个枚举临界值。

Duel Highlands changed from 15,362 CPU vs 13,205 device seeds/s at 8,193 inputs to 14,555 vs 21,934 at 16,385. Tiny Highlands already favored the device at 8,193 inputs. Thresholds approximate these observations at batch boundaries.

## 验证范围 / Validation scope

[数据](results/7800x3d-3070/)由 [profile_matrix.py](profile_matrix.py) 生成，用 [matrix_report.py](matrix_report.py) 检查。总计 702 次 CLI 运行，处理 4,334,270 个输入，去除各后端重复测试后是 1,155,236 个不同的地图类型、尺寸与种子组合。主测试按 17 种脚本各 6 个尺寸加极小镜像，共 103 组。秘密结社模式，目标帕依提提，镜像指定 `--start 1`。每次启动新进程，计入初始化、命中图后续处理与 CSV 输出。批量为 256，最后一批仅一张，测量时不并发运行其他测试。各模式总吞吐量按总输入除以总耗时。

The eight CSV files cover 702 CLI processes and 4,334,270 backend inputs, or 1,155,236 distinct script/size/seed combinations. The full matrix covers 17 scripts at six sizes plus Tiny Mirror. Each process scans for Paititi with Secret Societies enabled. Mirror uses `--start 1`. Times include startup, processing of surviving maps and CSV output. Timed processes run serially with a final one-map batch. Aggregate rates divide inputs by total seconds.

| Files | First | Inputs/profile | Threads | Profiles | Coverage |
|---|---:|---:|---:|---:|---|
| matrix-all, matrix-resident, matrix-auto | 610000 | 4,097 | 16 | 103 | cpu, terrain, device, resident, auto |
| matrix-ridges | 610000 | 4,097 | 16 | 2 | former Pangaea ridge defaults |
| matrix-recheck | 770000 | 8,193 | 16 | 38 | device lead below 10% over the faster of CPU and terrain, plus Duel/Tiny Pangaea with ridges |
| matrix-4t | 800000 | 4,097 | 4 | 11 | cpu, terrain, device |
| matrix-long | 830000 | 32,769 | 16 | 11 | cpu, terrain, device |
| matrix-threshold | 880000 | 16,385 | 16 | 1 | Duel Highlands crossover |

另外用 [batch_tests](../tests/batch.cpp) 对 103 种组合逐格对比独立 C++ CPU 生成结果。每种组合从 911000 开始连续 257 张，游戏种子 −175123，随机气温、世界年龄、海平面、降雨、资源，开启秘密结社和天启，`start=1`。每张图在全部 14 个阶段核对地形、区域、大洲、河流及流向、地貌、奇观、低地、资源与数量、出生点等已生成状态，并检查玩家和两条随机数流的状态与调用次数。共 **26,471 张地图、105,966,240 个地块、461,315 个出生点，零差异**。本轮未启动游戏，无法由 CPU/GPU 一致性排除两者共有的游戏还原误差。

The independent tile sweep used GPU device scans and C++ CPU worlds, 257 maps per profile from seed 911000 with game seed −175123. Temperature, world age, sea level, rainfall and resources were randomized, with Secret Societies, Apocalypse and `start=1`. All 14 checkpoints matched across **26,471 maps, 105,966,240 tiles and 461,315 starts**, including river flow, continents, wonders, lowlands, resource quantities, players and both RNG states and draw counts. This checks backend equivalence. A shared discrepancy with the game could remain. No new live game captures were taken.

回归测试通过 GPU 版 45/45、纯 CPU 版 37/37。两条自动 GPU 路径均注入初始化、提交、读回故障，验证 CPU 续跑及结果顺序。详见[恢复测试](RECOVERY.md)。

CTest passed 45/45 on the GPU build and 37/37 on CPU. [Recovery tests](RECOVERY.md) injected setup, submission and readback failures on both automatic GPU paths and verified ordered CPU continuation.

## 复现 / Reproduce

先构建纯 CPU 和原生 Windows GPU Release 版。每次使用空目录保存结果。脚本检查退出码、GPU 路径、输入总数、命中数、有序输出、分阶段淘汰数及全显存模式的上传量。主测试在同轮内逐字节比较 CSV。分开运行时用 CPU 输出的 SHA-256 比较。

Build both Release configurations. Use a fresh output directory. Each command uses the real CLI. The first run compares CSV bytes directly. Separate runs check SHA-256 against CPU output. The report verifies profile coverage, backend counts and rejection accounting.

```powershell
$cpu = 'build-cpu-only/civseed.exe'
$gpu = 'build-post/civseed.exe'
$bench = 'benchmarks/profile_matrix.py'
$out = 'build-perf/new-matrix'
New-Item -ItemType Directory -Path $out
$ref = "$out/matrix-all.csv"
python $bench $cpu $gpu $ref
python $bench $cpu $gpu "$out/matrix-recheck.csv" --count 8193 --first 770000 --recheck $ref
python $bench $cpu $gpu "$out/matrix-resident.csv" --backends resident --reference $ref
python $bench $cpu $gpu "$out/matrix-ridges.csv" --maps pangaea --sizes duel tiny --backends ridges --reference $ref
$special = @('--maps','highlands','tilted-axis','terra','mirror','continents','wetlands','--sizes','duel','tiny')
python $bench $cpu $gpu "$out/matrix-4t.csv" --threads 4 --first 800000 --count 4097 @special
python $bench $cpu $gpu "$out/matrix-long.csv" --first 830000 --count 32769 @special
python $bench $cpu $gpu "$out/matrix-threshold.csv" --first 880000 --count 16385 --maps highlands --sizes duel
python $bench $cpu $gpu "$out/matrix-auto.csv" --backends auto --reference $ref
python benchmarks/matrix_report.py $out
.\build-post\tests\batch_tests.exe --device-sweep 911000 257
ctest --test-dir build-post -j 5 --output-on-failure
ctest --test-dir build-cpu-only -j 5 --output-on-failure
```

## 每组种子每秒 / Per-profile seeds per second

| Map | Size | CPU | Terrain | Resident | Device | Auto choice | Auto |
|---|---|---:|---:|---:|---:|---|---:|
| lakes | duel | 6135 | 6828 | 6237 | 7335 | device | 7047 |
| lakes | tiny | 4054 | 4740 | 5129 | 6025 | device | 6263 |
| lakes | small | 3132 | 3534 | 4209 | 5010 | device | 5335 |
| lakes | standard | 2353 | 2719 | 3015 | 4300 | device | 4564 |
| lakes | large | 1888 | 2202 | 2449 | 4025 | device | 4216 |
| lakes | huge | 1597 | 1701 | 2069 | 2853 | device | 3493 |
| continents | duel | 3547 | 6552 | 6157 | 6247 | terrain | 6719 |
| continents | tiny | 2618 | 4941 | 5051 | 4980 | device | 5122 |
| continents | small | 2092 | 4078 | 3945 | 4435 | device | 4434 |
| continents | standard | 1760 | 3299 | 3209 | 3693 | device | 3808 |
| continents | large | 1504 | 2808 | 2812 | 3212 | device | 3365 |
| continents | huge | 1277 | 2418 | 2206 | 2868 | device | 2949 |
| pangaea | duel | 4531 | 6503 | 7148 | 7377 | device | 7176 |
| pangaea | tiny | 3861 | 5141 | 5367 | 6222 | device | 6216 |
| pangaea | small | 3226 | 4228 | 4967 | 5697 | device | 5532 |
| pangaea | standard | 2720 | 3354 | 3331 | 4996 | device | 5078 |
| pangaea | large | 2140 | 2790 | 2904 | 4353 | device | 4536 |
| pangaea | huge | 1953 | 2426 | 2460 | 4037 | device | 4115 |
| continents-islands | duel | 3303 | 6165 | 5991 | 6131 | device | 6121 |
| continents-islands | tiny | 2321 | 4556 | 4931 | 4959 | device | 4944 |
| continents-islands | small | 2002 | 3612 | 4035 | 4252 | device | 4195 |
| continents-islands | standard | 1585 | 2884 | 3122 | 3486 | device | 3595 |
| continents-islands | large | 1348 | 2229 | 2641 | 2975 | device | 3356 |
| continents-islands | huge | 1119 | 2044 | 2170 | 2656 | device | 2808 |
| seven-seas | duel | 3205 | 5637 | 6621 | 6950 | device | 7347 |
| seven-seas | tiny | 2659 | 4148 | 5561 | 5633 | device | 6184 |
| seven-seas | small | 2235 | 3346 | 4312 | 5387 | device | 5511 |
| seven-seas | standard | 1835 | 2806 | 3037 | 4760 | device | 4971 |
| seven-seas | large | 1618 | 2268 | 2567 | 4252 | device | 4416 |
| seven-seas | huge | 1382 | 1936 | 2313 | 3766 | device | 3939 |
| highlands | duel | 15164 | 7253 | 6859 | 8051 | cpu | 14579 |
| highlands | tiny | 8221 | 5218 | 5563 | 6533 | cpu | 7665 |
| highlands | small | 5422 | 3991 | 4341 | 5898 | device | 6015 |
| highlands | standard | 3741 | 3072 | 2869 | 4926 | device | 5485 |
| highlands | large | 2867 | 2348 | 2405 | 4239 | device | 4545 |
| highlands | huge | 2274 | 1945 | 2024 | 3296 | device | 3586 |
| archipelago | duel | 6880 | 8203 | 7368 | 6906 | device | 8058 |
| archipelago | tiny | 4998 | 6183 | 6095 | 6002 | device | 5551 |
| archipelago | small | 4095 | 4898 | 4883 | 5185 | device | 5634 |
| archipelago | standard | 3379 | 3791 | 3531 | 4537 | device | 4680 |
| archipelago | large | 2652 | 2926 | 3025 | 3944 | device | 4290 |
| archipelago | huge | 2331 | 2653 | 2589 | 3807 | device | 3828 |
| inland-sea | duel | 7257 | 7734 | 7011 | 7462 | device | 7235 |
| inland-sea | tiny | 5206 | 5479 | 6009 | 6656 | device | 6694 |
| inland-sea | small | 3758 | 4091 | 4541 | 5933 | device | 6329 |
| inland-sea | standard | 2949 | 3147 | 3010 | 4965 | device | 5277 |
| inland-sea | large | 2268 | 2646 | 2549 | 4343 | device | 4419 |
| inland-sea | huge | 1937 | 2118 | 2129 | 3728 | device | 4154 |
| fractal | duel | 4622 | 6205 | 7186 | 7107 | device | 8222 |
| fractal | tiny | 3799 | 5145 | 5766 | 6553 | device | 7201 |
| fractal | small | 3167 | 3999 | 4811 | 5898 | device | 6421 |
| fractal | standard | 2669 | 3338 | 3278 | 5154 | device | 5324 |
| fractal | large | 2153 | 2739 | 2822 | 4510 | device | 4775 |
| fractal | huge | 1887 | 2344 | 2530 | 4240 | device | 4269 |
| island-plates | duel | 4545 | 7016 | 7023 | 6460 | device | 7143 |
| island-plates | tiny | 3671 | 5811 | 6398 | 6249 | device | 5940 |
| island-plates | small | 2915 | 4502 | 4882 | 5129 | device | 5464 |
| island-plates | standard | 2547 | 3367 | 3322 | 4574 | device | 4813 |
| island-plates | large | 2127 | 2695 | 2674 | 4202 | device | 4320 |
| island-plates | huge | 1900 | 2455 | 2076 | 3853 | device | 3767 |
| primordial | duel | 3997 | 6157 | 6756 | 7080 | device | 7382 |
| primordial | tiny | 2995 | 4228 | 5384 | 6069 | device | 6224 |
| primordial | small | 2421 | 3583 | 4366 | 5260 | device | 6129 |
| primordial | standard | 2063 | 2892 | 3122 | 4945 | device | 5129 |
| primordial | large | 1758 | 2386 | 2526 | 4411 | device | 4425 |
| primordial | huge | 1553 | 2008 | 2272 | 3763 | device | 4117 |
| small-continents | duel | 2963 | 6448 | 6527 | 6281 | device | 6352 |
| small-continents | tiny | 2436 | 4747 | 5114 | 5303 | device | 5322 |
| small-continents | small | 2062 | 3772 | 4419 | 4862 | device | 5063 |
| small-continents | standard | 1696 | 3052 | 3177 | 4303 | device | 4381 |
| small-continents | large | 1497 | 2629 | 2786 | 3810 | device | 3959 |
| small-continents | huge | 1285 | 2255 | 2422 | 3412 | device | 3729 |
| splintered-fractal | duel | 4178 | 6442 | 7195 | 7239 | device | 7398 |
| splintered-fractal | tiny | 3502 | 4768 | 5693 | 6117 | device | 6540 |
| splintered-fractal | small | 2919 | 3897 | 4653 | 5618 | device | 5881 |
| splintered-fractal | standard | 2445 | 3202 | 3325 | 5070 | device | 5227 |
| splintered-fractal | large | 2078 | 2634 | 2820 | 4369 | device | 4701 |
| splintered-fractal | huge | 1737 | 2278 | 2440 | 4126 | device | 4099 |
| terra | duel | 2720 | 5735 | 5645 | 5281 | terrain | 6076 |
| terra | tiny | 2042 | 4342 | 4236 | 4165 | device | 4154 |
| terra | small | 1696 | 3537 | 3626 | 3340 | device | 3736 |
| terra | standard | 1315 | 2853 | 2774 | 3027 | device | 3106 |
| terra | large | 1132 | 2338 | 2301 | 2489 | device | 2643 |
| terra | huge | 991 | 1922 | 2007 | 2068 | device | 2146 |
| tilted-axis | duel | 2500 | 4781 | 4441 | 3967 | terrain | 4901 |
| tilted-axis | tiny | 1825 | 3447 | 3574 | 3107 | terrain | 3309 |
| tilted-axis | small | 1267 | 2348 | 2648 | 2281 | terrain | 2585 |
| tilted-axis | standard | 1197 | 2129 | 2266 | 2217 | device | 2260 |
| tilted-axis | large | 961 | 1793 | 1877 | 1761 | device | 1854 |
| tilted-axis | huge | 946 | 1615 | 1708 | 1758 | device | 1808 |
| wetlands | duel | 3504 | 6623 | 6029 | 5996 | terrain | 6713 |
| wetlands | tiny | 2579 | 4976 | 4802 | 4533 | device | 4899 |
| wetlands | small | 2112 | 3964 | 4120 | 4057 | device | 4281 |
| wetlands | standard | 1735 | 3192 | 3218 | 3402 | device | 3458 |
| wetlands | large | 1470 | 2642 | 2583 | 3126 | device | 3140 |
| wetlands | huge | 1261 | 2300 | 2252 | 2659 | device | 2808 |
| shuffle | duel | 5268 | 6711 | 6500 | 6108 | device | 6542 |
| shuffle | tiny | 4008 | 5091 | 5185 | 5259 | device | 5854 |
| shuffle | small | 3284 | 4012 | 4429 | 4343 | device | 4637 |
| shuffle | standard | 2706 | 3324 | 3191 | 3857 | device | 4266 |
| shuffle | large | 2274 | 2687 | 2503 | 3595 | device | 3733 |
| shuffle | huge | 1923 | 2359 | 2378 | 2946 | device | 3260 |
| mirror | tiny | 4546 | 6332 | 5349 | 5437 | terrain | 6492 |
