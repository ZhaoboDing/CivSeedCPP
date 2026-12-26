# Credits and third-party notices / 致谢与第三方说明

## Civ6 Seed Scout

[bingyang1132/civ6-seed-scout](https://github.com/bingyang1132/civ6-seed-scout) is the original Python project. Its map generation pipeline, player selection logic and MapDump capture workflow were used as references for this implementation. The original copyright notice is retained in the [MIT license](LICENSE).

原始 Python 项目由 bingyang1132 开发。CivSeedCPP 参考了它的地图生成流程、玩家抽取逻辑及 MapDump 采集方式，并在 [MIT 许可证](LICENSE) 中保留原作者的版权声明。

## Civ6SeedLab-CPP

The AVX2 ridge kernel, incremental continent center selection, hex rings, river bank tracking, landmass retries, lake placement and lowland scoring draw on
[legengen/Civ6SeedLab-CPP at 17a81a4](https://github.com/legengen/Civ6SeedLab-CPP/tree/17a81a464fd7dfbcffbc9ac21b2a59f96c3941a1)
(`src/terrain.cpp`, `src/continents.cpp`, `src/engine.cpp`, `src/water.cpp`, `src/resources.cpp` and `src/maps/generator.cpp`). Copyright (c) 2026 legengen. The [MIT license](LICENSE) includes the original notice.

AVX2 山脊生成、大陆中心增量选择、六角格邻域表、河岸标记、陆块重试、放湖与低地评分优化借鉴了 legengen 的 Civ6SeedLab-CPP。原作者的版权声明已保留在 [MIT 许可证](LICENSE) 中。

## Civilization VI

Civilization VI is developed by Firaxis Games. The game and its trademarks belong to their respective owners. This independent project has no affiliation with or endorsement by Firaxis Games, 2K or Take-Two Interactive. The source includes rule identifiers, numerical parameters and test digests. Game DLLs, scripts, artwork, music and databases are not distributed.

《文明 VI》由 Firaxis Games 开发，游戏及商标归各自权利人所有。本项目为非官方独立工具。源码含规则标识、数值参数与测试摘要。发布内容不含游戏 DLL、脚本、美术、音乐或数据库。

## Windows x64 release

The Windows executable is built with LLVM-MinGW. The binary ZIP includes `LLVM-MinGW-LICENSE.TXT` from the toolchain. The project MIT license applies to the project code. Third-party components retain their own terms.

Windows 可执行文件使用 LLVM-MinGW 构建，二进制压缩包内附工具链的 `LLVM-MinGW-LICENSE.TXT`。项目代码采用 MIT 许可，第三方组件保留各自许可条款。
