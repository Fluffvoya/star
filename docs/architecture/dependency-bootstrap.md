# 依赖构建入口

在仓库根执行。需要 Git、CMake 3.28+、Ninja 和目标平台原生 C++23 工具链。Windows 默认在 MSVC x64 开发环境运行，MinGW 单独加 `-DSTAR_MINGW=ON`。Linux 需要发行版提供的窗口、音频和图形开发包。macOS 在 Apple Silicon 上安装 Apple SDK。完整编辑器和工具构建还要准备 libclang 及其头文件。

```sh
cmake -DSTAR_PRESET=win-dev -DSTAR_SET=minimal -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=linux-dev -DSTAR_SET=full -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=mac-shipping -DSTAR_SET=game -P tools/bootstrap.cmake
```

每行在对应系统运行。预设后缀可选 debug、dev、profile、shipping。默认 minimal 不启用样例、物理、编辑器。basic 仅限 Windows，启用 D3D11 游戏示例并关闭 Vulkan 和 D3D12。game 启用物理、骨骼动画、示例及 Windows D3D12。tools 启用编辑器、资产管线、UI 和头文件工具。full 合并 game 和 tools。后两种只用于开发配置。

- `-DSTAR_PREPARE_ONLY=ON` 只准备子模块和工具。已有 VCPKG_ROOT 版本不符时尝试在 .local/star-tools 安装锁定版本。在线首次使用需要访问 GitHub。Slang 归档按宿主校验 SHA256。
- `-DSTAR_CONFIGURE_ONLY=ON` 完成安装、配置和审计后停止。输出目录为 build/预设-平台-功能集。更换编译器或 SDK 请使用新的构建目录。
- `-DSTAR_OFFLINE=ON` 要求已有工具和子模块，传递 vcpkg --no-downloads。先在线运行同一组合以预热缓存。此选项不代替断网实测。
- 默认执行构建和 CTest。分析单个 Ninja 目录可运行 `cmake -Dtree=build/win-shipping-x64-mingw-game -P cmake/dependencies/Audit.cmake`。

详见[设计与验收范围](cross-platform-dependencies.md)。命令支持情况以各阶段报告为准。

## 独立游戏模块

动态配置完成构建后，使用 `cmake --install build/win-dev-x64-mingw-minimal --prefix build/sdk` 安装开发头文件和导入目标。独立项目将 StarEngine_DIR 指向安装目录的 lib/cmake/StarEngine，或直接指向构建目录下的 sdk。使用 `find_package(StarEngine CONFIG REQUIRED COMPONENTS Scene)` 和 `Star::Scene`。编译器版本、配置、平台和指针位宽必须匹配，运行时由引擎宿主提供动态依赖。静态游戏继续通过 STAR_GAME_MODULE_PROJECT 接入。

直接配置可用 STAR_VULKAN=ON、AUTO、OFF 和 STAR_MIMALLOC=REQUIRED、AUTO、OFF。发布时 AUTO 分配器要求 mimalloc 可用。Vulkan 默认 AUTO，bootstrap 显式选择后端。
