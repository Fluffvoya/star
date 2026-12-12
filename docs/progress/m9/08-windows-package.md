# M9 阶段 06 Windows ZIP 包体与依赖收集

- 日期 2026-12-12
- 实现分支 `feat/m9-package-windows`

[`PackageWindowsGame.cmake`](../../../cmake/PackageWindowsGame.cmake) 将 Shipping 启动器和 Cook 产出的 Game.pak 打成 ZIP。脚本检查 PE 依赖、复制非系统 DLL、收集指定许可证，并支持可选的 Agility SDK、VC++ Redistributable 和 SignTool 签名。

通过 `cmake -P` 执行脚本。必填参数为 `launcher`、`pak`、`output_dir`、`game_name` 和 `objdump`，以 `-D名称=值` 传入。使用 `runtime_dirs` 提供 DLL 搜索目录，使用 `license_files` 提供 `名称=文件路径` 的条目列表，两者使用 CMake 列表格式。签名使用 `signtool`、`signing_thumbprint` 和可选 `timestamp_url`。

在 Windows x64 MinGW 构建上生成 Fixture.zip。把 ZIP 解压到新目录，使用只包含系统目录的 PATH 执行包内启动器，成功加载场景并生成用户日志。签名、独立干净机器和示例游戏验收仍待完成。
