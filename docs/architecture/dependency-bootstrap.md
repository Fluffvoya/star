# 依赖构建入口

在仓库根执行。需要 Git、CMake 3.28+、Ninja 和目标平台原生 C++23 工具链。Windows 默认在 MSVC x64 开发环境运行，MinGW 单独加 `-DSTAR_MINGW=ON`。Linux 需要发行版提供的窗口、音频和图形开发包。macOS 在 Apple Silicon 上安装 Apple SDK。完整编辑器和工具构建还要准备 libclang 及其头文件。

```sh
cmake -DSTAR_PRESET=win-dev -DSTAR_SET=minimal -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=linux-dev -DSTAR_SET=full -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=mac-shipping -DSTAR_SET=game -P tools/bootstrap.cmake
```

每行在对应系统运行。预设后缀可选 debug、dev、profile、shipping。默认 minimal 不启用样例、物理、编辑器。game 启用物理、骨骼动画、示例及 Windows D3D12。tools 启用编辑器、资产管线、UI 和头文件工具。full 合并 game 和 tools。后两种只用于开发配置。

- `-DSTAR_PREPARE_ONLY=ON` 只准备子模块和工具。已有 VCPKG_ROOT 版本不符时尝试在 .local/star-tools 安装锁定版本。在线首次使用需要访问 GitHub。Slang 归档按宿主校验 SHA256。
- `-DSTAR_CONFIGURE_ONLY=ON` 完成安装、配置和审计后停止。输出目录为 build/预设-平台-功能集。更换编译器或 SDK 请使用新的构建目录。
- `-DSTAR_OFFLINE=ON` 要求已有工具和子模块，传递 vcpkg --no-downloads。先在线运行同一组合以预热缓存。此选项不代替断网实测。
- 默认执行构建和 CTest。分析单个 Ninja 目录可运行 `cmake -Dtree=build/win-shipping-x64-mingw-game -P cmake/dependencies/Audit.cmake`。

详见[设计与验收范围](cross-platform-dependencies.md)。命令支持情况以各阶段报告为准。
