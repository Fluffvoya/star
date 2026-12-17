# Star Engine 1.0 完整构建指南

[决定] Debug 和 Development 使用动态模块。Profile 和 Shipping 使用单体运行时。
完整工具链选 **Development full**，发布游戏另建 **Shipping game**。
前者提供编辑器、资产管线、反射工具、UI、物理、动画、示例及 SDK，后者提供静态游戏启动器和示例。
如果已有 Windows 开发包，直接看[使用指南](engine-guide.md)。

## 1. 准备宿主

所有构建命令从仓库根目录运行。需要 Git、CMake 3.28+、Ninja、C 和 C++23 编译器。
先检查 `git submodule status --recursive`。新克隆执行 `git submodule update --init --recursive`。
若子模块有本地修改或提交偏离，先保留并核对，bootstrap 会拒绝脏源码。

| 正式目标 | 宿主工具 | 开发目录中的平台名 |
| --- | --- | --- |
| Windows x64 | Windows SDK，MSVC x64 开发终端或 WinLibs MinGW-w64，PowerShell 7 | x64-windows 或 x64-mingw |
| Linux x64 | 原生 GCC/Clang，发行版窗口、音频和图形开发包，Vulkan 驱动 | x64-linux |
| macOS arm64 | Apple SDK、Clang、Metal，部署目标 13.0 | arm64-osx |

Intel Mac 尽力支持，bootstrap 没有独立 Intel Mac 组合。本轮实际验证 Windows x64 MinGW，
使用 GNU 16.2.0、MinGW-w64 14.0.0、CMake 4.4.2、LLVM 23.1.6 和 Slang 2026.18.2。
Linux 本机结果见[验收记录](progress/m9/31-linux-validation.md)。MSVC、macOS 和干净机器仍需独立验证。

- full 和 tools 需要 LLVM 18+ 的 libclang 头文件、导入库、运行库与同版本 clang 驱动。
  Windows 使用支持 DXBC 的 Slang 环境。图形验收需要可用桌面和驱动。
  Vulkan 专项另需 Vulkan 1.3、验证层及 spirv-val。
- 首次构建允许访问 GitHub 和依赖下载源。工具锁在 `cmake/dependencies/tools.lock.json`。
  可设置 `VCPKG_ROOT` 指向匹配提交。脚本会检查 vcpkg 版本，并在需要时准备本地工具。
  Slang 归档按平台校验 SHA256。保留 `.local/star-tools`、`.local/notices` 和 vcpkg 缓存。
- 预设格式为 `win|linux|mac` 加 `-debug|-dev|-profile|-shipping`。
  功能集默认 minimal。tools 含开发工具，game 含物理、骨骼动画与示例，full 合并两者。
  Windows basic 关闭 Vulkan 与 D3D12。仅 debug/dev 可用 tools 和 full。

## 2. Windows 全功能构建

在 PowerShell 7 使用以下 MinGW 路线。确认 PATH 中的 clang 对应真实 LLVM 安装，若命中 shim，
手动设置 `$llvm` 为 LLVM 根目录。每一步检查退出码，失败先处理首条错误。

```powershell
Get-Command git, cmake, ninja, gcc, g++, clang
$llvm = Split-Path (Split-Path (Get-Command clang.exe).Source)
$common = @('-DSTAR_MINGW=ON')
$tools = @(
    "-DSTAR_LIBCLANG_INCLUDE_DIR=$llvm/include"
    "-DSTAR_LIBCLANG_LIBRARY=$llvm/lib/libclang.lib"
    "-DSTAR_CLANG_DRIVER=$llvm/bin/clang.exe"
)
$dev = 'build/win-dev-x64-mingw-full'
$ship = 'build/win-shipping-x64-mingw-game'
$kit = "$PWD/build/shipping-samples"
$env:CMAKE_BUILD_PARALLEL_LEVEL = '8'
cmake -DSTAR_PRESET=win-dev -DSTAR_SET=full @common @tools -P tools/bootstrap.cmake
if ($LASTEXITCODE) { throw 'Development failed' }
cmake -DSTAR_PRESET=win-shipping -DSTAR_SET=game @common -DSTAR_PACKAGE=ON `
    "-DSTAR_SAMPLE_PACKAGE_DIR=$kit" -P tools/bootstrap.cmake
if ($LASTEXITCODE) { throw 'Shipping failed' }
& "$kit/verify_windows_samples.ps1" -RequireHashes -CheckD3D11
```

每次打包用新的 `$kit`。脚本按配置、依赖审计、编译、CTest、可选打包的顺序执行。
构建目录包含 bin、lib 和 `dependencies/versions.json`。Windows MinGW 开发使用
`star-x64-mingw-dev`，Shipping 使用 `x64-mingw-static`。保留各自的 vcpkg 安装树。
切换编译器、架构或 SDK 时使用新的源码工作目录或移开旧构建树。

MSVC 路线在 x64 开发终端移除 MinGW 开关，把目录中的 x64-mingw 换成 x64-windows。
Shipping 使用 x64-windows-static-md。打包需 VCToolsRedistDir 或指定
`-DSTAR_VC_REDIST=安装包绝对路径`。下节开发包脚本只适用于上述 WinLibs 组合。

## 3. 安装 SDK 和生成开发包

仅安装 SDK 执行 `cmake --install $dev --prefix build/sdk`，可从
`build/sdk/lib/cmake/StarEngine` 导入 SDK。动态依赖由宿主提供。
生成完整开发包时脚本会另行安装 SDK，无需先安装到系统。

准备对应 LLVM 版本的官方 LICENSE.TXT。下面示例适用本次 LLVM 23.1.6，
其他版本请换成对应源码的许可。WinLibs 声明由上一步示例打包缓存。

```powershell
$revision = '5b10d2d74929eae78912771222c9855af97496f4'
Invoke-WebRequest "https://raw.githubusercontent.com/llvm/llvm-project/$revision/llvm/LICENSE.TXT" `
    -OutFile build/llvm-license.txt
./tools/package_windows_engine.ps1 -SampleDirectory $kit -LlvmLicense build/llvm-license.txt
$engine = "$PWD/build/star-engine-1-0-0-win64"
Get-FileHash "$engine.zip"
Get-Content "$engine.zip.sha256"
& "$engine/bin/star-editor.exe" "--project=$engine/starter/starter.starproject" --d3d11 --frames=60
```

生成同名目录、ZIP 和 SHA256 文件。重复执行时通过 `-Output` 指定新目录。
从已完成测试的专用构建树整理文件，避免把私人资产放到 bin。包内有启动脚本、动态模块、
工具、运行库、着色器、SDK、模板、模块示例、文档、许可和双示例验收包。
工具开发仍需本机编译器和 LLVM 资源头，换机器开发时建议重新构建 StarHeaderTool。
此包用于本地开发，未签名。外部分发前复核第三方许可、平台运行库和签名要求。

## 4. 从项目生成游戏

以下命令接续第 2、3 节，使用模板副本。自定义游戏先确认 GameVersion、启动场景、
模块、资产与 .meta。下面将开发包中的许可作为保守集合传入，正式发布应按实际链接项复核。
项目打包的依赖清单可能为空，不能据此推断没有第三方依赖。

```powershell
Copy-Item ./samples/starter ./build/my-game -Recurse
$project = "$PWD/build/my-game/starter.starproject"
$runtime = Split-Path (Get-Command g++.exe).Source
$licenses = (Get-ChildItem "$engine/licenses/*.txt" | ForEach-Object {
    "$($_.BaseName)=$($_.FullName)"
}) -join ';'
& "$engine/bin/star.exe" cook --project $project --platform windows --config shipping
if ($LASTEXITCODE) { throw 'Cook failed' }
& "$engine/bin/star.exe" package --project $project --platform windows --config shipping `
    --build-dir $ship --output "$PWD/build/my-release" --runtime-dirs $runtime --license-files $licenses
if ($LASTEXITCODE) { throw 'Package failed' }
Expand-Archive ./build/my-release/Starter.zip ./build/my-unpacked
./build/my-unpacked/Starter/Starter.exe --verify
```

`--verify` 检查启动和加载，模板没有可玩的关卡。package 会按项目游戏版本重新配置指定的
Shipping 构建树、构建 StarGame、Cook 并收集运行库。保留原源码、CMake 缓存与
`bin/star-package`。请为不同项目使用独立构建树，避免游戏版本与模块相互影响。

自定义模块需提供定义静态库的 CMake 工程和返回 GameModuleDescriptor 的入口。
在 package 前执行以下命令，将路径、目标和符号换成自己的值。动态模块仍需可供开发端 Cook 加载。

```powershell
cmake -S . -B $ship "-DSTAR_GAME_MODULE_PROJECT=$PWD/my-static-game" `
    "-DSTAR_GAME_STATIC_MODULES=MyGame=getMyGameDescriptor"
cmake --build $ship --target StarGame
```

## 5. 其他宿主与验证

### Linux x64

从仓库根目录运行。先按第 1 节准备依赖，另需 binutils 的 readelf。
准备 Autoconf、Automake、Libtool、Perl、pkg-config 和支持 venv 的 Python 3。
libsystemd 端口会在虚拟环境安装 Jinja2。Development full 使用动态模块。
bootstrap 完成后，在同一构建树开启 Vulkan 专项。下列命令假设两个显示服务均可用，
也可在各自会话分别执行。记录 X11 是否经 XWayland 接入。

```sh
set -e
dev=build/linux-dev-x64-linux-full
cmake -DSTAR_PRESET=linux-dev -DSTAR_SET=full -P tools/bootstrap.cmake
cmake -S . -B "$dev" -DSTAR_TEST_VULKAN=ON
cmake --build "$dev"
(
    unset SDL_VIDEO_DRIVER
    export VK_LAYER_VALIDATE_SYNC=1 STAR_TEST_REQUIRE_VULKAN=1 STAR_TEST_VULKAN_VALIDATION=1
    SDL_VIDEODRIVER=wayland ctest --test-dir "$dev" --no-tests=error -V
    SDL_VIDEODRIVER=x11 ctest --test-dir "$dev" --no-tests=error -V -R '^(sprite-vulkan|vulkan-.*|rhi-tests)$'
    for driver in wayland x11; do
        SDL_VIDEO_DRIVER="$driver" "$dev/bin/star-editor" --vulkan --validation --frames=30
    done
)
```

CTest 使用 SDL_VIDEODRIVER，让无窗口测试能覆盖为 dummy。仅筛选 vulkan 标签会漏掉
rhi-tests 和 sprite-vulkan。检查两个显示路径均运行精灵、场景、Cook 后场景和两组三角形，
编辑器输出 RHI=vulkan 并完成 30 帧。核对 GPU 和验证层日志，跳过、缺项或验证错误均需单列。

Shipping game 使用单体运行时。本机包可能需要高于 glibc 2.35 的符号版本。
正式候选包需在固定容器内重新构建，并在最低环境验证。每次选择新目录。验收脚本使用 Python 3.12+ 标准库，
会执行包内程序，仅对可信构建产物运行。

```sh
set -e
kit=$(mktemp -d "$PWD/build/linux-samples-XXXXXX")
cmake -DSTAR_PRESET=linux-shipping -DSTAR_SET=game -DSTAR_PACKAGE=ON \
    -DSTAR_SAMPLE_PACKAGE_DIR="$kit" -P tools/bootstrap.cmake
python3 tests/verify_linux_samples.py "$kit" wayland
python3 tests/verify_linux_samples.py "$kit" x11
```

[验收脚本](../tests/verify_linux_samples.py)输出两个 tar.gz 的 SHA256，在临时目录逐文件核对
Content/runtime-files.json，检查许可与依赖清单，清除子进程的 LD_LIBRARY_PATH 和 LD_PRELOAD。
每款游戏须通过玩法自检和 Vulkan 12 帧呈现。删除临时副本中的 Game.pak 后须以状态码 1
报告缺包。归档哈希用于比对同一批产物，交付前另按[发布清单](progress/m9/31-linux-validation.md)验证最低环境。

### macOS arm64

两个示例分别打为包含 app 的 ZIP。签名与公证需要独立身份和主机工具。

```sh
cmake -DSTAR_PRESET=mac-dev -DSTAR_SET=full -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=mac-shipping -DSTAR_SET=game -DSTAR_PACKAGE=ON -P tools/bootstrap.cmake
```

### Windows 增量验证

增量验证可直接针对第 2 节已配置的目录执行。

```powershell
cmake --build $dev
ctest --test-dir $dev --output-on-failure
ctest --test-dir $ship --output-on-failure
ctest --test-dir $dev -L d3d11 --output-on-failure
cmake "-Dtree=$dev" -P cmake/dependencies/Audit.cmake
cmake -DSTAR_CHECK_ONLY=ON -P tools/verify_dependency_matrix.cmake
```

- `STAR_CHECK_ONLY` 仅检查 12 组预设映射。使用 `ctest --test-dir $dev -N` 查看实际注册项。
  确认反射生成、编辑器、Cook、模块和 D3D11 测试在列。Windows 双示例还需运行第 2 节验收脚本，
  核对显式 Basic、自动回退、默认呈现、玩法和缺 Pak。记录真实后端及驱动。
- 需要 Vulkan 专项时，将验证层清单目录加入 VK_LAYER_PATH，配置
  `cmake -S . -B $dev -DSTAR_TEST_WINDOWS_VULKAN=ON "-DSTAR_SPIRV_VAL=验证器绝对路径"`，
  重新构建并执行 `ctest --test-dir $dev -L windows-vulkan --output-on-failure`。
- 内存不足时降低并行度。DLL 加载失败先查 bin、匹配的 MinGW 和 LLVM 路径。
  找不到配置时检查是否混用预设默认目录与 bootstrap 目录。
  `-DSTAR_PREPARE_ONLY=ON` 只准备工具，`-DSTAR_CONFIGURE_ONLY=ON` 配置并审计后停止。
  同一组合在线预热后可在 `-P` 前加 `-DSTAR_OFFLINE=ON`，缓存不全时需先恢复缺失的依赖。
