# 跨平台打包命令

- 实现分支 `feat/m9-package-command`

`star package --project Game.starproject --platform windows --config shipping --output Build/Release` 构建已配置的单体 Shipping 启动器，执行 Cook，收集依赖和许可证，并输出平台包体。可用 `--build-dir` 选择构建目录。运行时依赖搜索路径和许可证映射可分别用 `--runtime-dirs` 和 `--license-files` 提供。

Windows 输出 ZIP，支持 SignTool。Linux 输出 tar.gz，启动器使用 `$ORIGIN/lib` 查找随包库。macOS 输出含 app bundle 的 ZIP，集成 codesign、notarytool 和 stapler。签名和公证需要主机工具与签名身份。

Windows x64 MinGW 本机通过命令行构建、Cook、ZIP 生成、解压和 Shipping 启动。发布包附带资产登记和按资产类型统计的未压缩字节数，实测报告中的材质和场景分别为 144 与 140 字节。Windows 发布签名及 Linux 和 macOS 原生流程未实测。
