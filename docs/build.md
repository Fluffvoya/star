# Star Engine 1.0 完整构建指南

[决定] Debug 和 Development 使用动态模块。Profile 和 Shipping 使用单体运行时。
完整工具链选 **Development full**，发布游戏另建 **Shipping game**。
前者提供编辑器、资产管线、反射工具、UI、物理、动画、示例及 SDK，后者提供静态游戏启动器和示例。
如果已有 Windows 开发包，直接看[使用手册](engine-guide.md)或[入门教程](tutorials.md)。

## 1. Windows 发布机

Windows x64 仅保证 MSVC，Clang/clang-cl 和 GCC/MinGW 作为主编译器均不保证。
在 x64 Native Tools 开发终端启动 PowerShell 7。准备：

- MSVC 19.40+（含 Windows SDK、dumpbin 和 x64 VC 运行库安装包），无需 VS IDE。
- LLVM 18+，含同版本 clang.exe、libclang.dll、头文件和导入库。
- Git、官方独立 Windows CMake 3.28+ 解压目录、原生 Ninja 和对应许可证。不要使用 MinGW 内嵌的 CMake。
- 首次联网获取子模块、锁定的 vcpkg 和 Slang。需要可运行 D3D11 的桌面，使用干净工作区和新的输出目录。

## 2. 生成完整发布包

在仓库根执行。已在 PATH 的官方 CMake、LLVM 可省略路径参数。默认在 Ninja 旁找 LICENSE，在 VCToolsRedistDir 找 vc_redist.x64.exe。

```powershell
pwsh -File tools/build_windows_engine.ps1 -CMakeRoot D:/tools/cmake -LlvmRoot D:/tools/llvm `
    -NinjaLicense D:/tools/ninja/LICENSE -VcRedist D:/tools/vc_redist.x64.exe
```

编辑器和 SDK 使用 Development full（/O2 /Oi，保留动态模块）；游戏使用 Shipping game
（/O2 /Oi /Ot、NDEBUG、/OPT:REF、/OPT:ICF）。不使用 Debug，也不把单体游戏当编辑器。
流程包括依赖审计、两套 CTest、双示例 D3D11 验证、安装 SDK、从暂存包编译独立模块及构建和验证 Starter。
原生项目验收还会修改 Runner，注入编译错误，核对旧 DLL 和条件编译造成的字段差异都能阻止打包，
再验证 Prefab 保存重开、D3D11 编辑器和静态游戏的计步结果。在仓库根目录可单独运行
`./tools/verify_native_project.ps1 -Kit D:/Star -Build D:/Star/shipping -Work D:/Checks/runner`。
使用已配置的专用 Shipping 构建树和全新的工作目录。脚本会把该构建树切换到测试项目。
成功后在 build 下生成带时间戳的目录、ZIP 和 SHA256。发布前另在干净主机解压，验证编辑器、各后端、
回退和签名，并核对许可证及再分发权限。构建成功不等于图形验收成功。

引擎 ZIP 根目录的 `README.md` 是离线入口。打包脚本保留 Git 跟踪的 `docs/` 目录结构，
并在生成校验和前检查归档中的文档路径和文件大小。新增文档和插图需纳入版本控制。
独立游戏 ZIP 不包含引擎手册。

## 3. 解压后使用（Windows）

无需 Git、额外安装 CMake、Ninja、vcpkg、Slang 或联网下载依赖。主机只需与 SDK 匹配的
MSVC x64 工具链（含 Windows SDK）及完整 LLVM/Clang（bin 在 PATH）。编译器版本见包内 toolchain.txt。
在 x64 开发终端运行系统 PowerShell，进入解压目录，执行 `. ./environment.ps1`。
双击 start.cmd 可打开编辑器。场景、资产、反射模块、示例与 Cook 见[使用指南](engine-guide.md)。
依赖和许可分别保留在 dependencies、licenses 和 tools 各自目录，不能只复制 bin。

## 4. 从项目生成游戏

在开发包根目录执行。shipping.ps1 使用 source 和预编译静态依赖生成可重定位的本机构建树。
各项目使用独立目录；移动开发包后重新生成。以下使用无自定义模块的模板副本。

```powershell
. ./environment.ps1
Copy-Item ./starter ./my-game -Recurse
$ship = "$PWD/my-shipping"
./shipping.ps1 -Build $ship
$licenses = (Get-ChildItem ./licenses/*.txt | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
./bin/star.exe package --project "$PWD/my-game/starter.starproject" --platform windows --config shipping `
    --build-dir $ship --output "$PWD/my-release" --vc-redist "$PWD/tools/vc_redist.x64.exe" --license-files $licenses
if ($LASTEXITCODE) { throw 'Package failed' }
Expand-Archive ./my-release/Starter.zip ./my-unpacked
./my-unpacked/Starter/Starter.exe --verify
```

package 重建 StarGame、Cook 并收集运行库。输出 ZIP 不可已存在。按实际依赖补充项目许可。
自定义模块必须同时提供供 Cook 加载的动态模块和定义静态库的 CMake 项目。在 package 前配置：

```powershell
cmake -S ./source -B $ship "-DSTAR_GAME_MODULE_PROJECT=$PWD/my-static-game" `
    "-DSTAR_GAME_STATIC_MODULES=MyGame=getMyGameDescriptor"
cmake --build $ship --target StarGame
```

## 5. 源码开发与其他平台

Windows 增量验证使用 `$dev = 'build/win-dev-x64-windows-full'`、`$ship = 'build/win-shipping-x64-windows-game'`。
macOS arm64 为完整支持目标，暂无实机，仅做代码适配。Linux 不保证构建。以下为源码仓库命令。

### Linux x64

从仓库根目录运行。准备 Git、CMake、Ninja 和 C++23 工具链，另需 binutils 的 readelf。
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

`tests/verify_linux_samples.py`输出两个 tar.gz 的 SHA256，在临时目录逐文件核对
Content/runtime-files.json，检查许可与依赖清单，清除子进程的 LD_LIBRARY_PATH 和 LD_PRELOAD。
每款游戏须通过玩法自检和 Vulkan 12 帧呈现。删除临时副本中的 Game.pak 后须以状态码 1
报告缺包。归档哈希用于比对同一批产物，交付前另行验证最低环境。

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
- 内存不足时降低并行度。DLL 加载失败先查 bin、匹配的 MSVC 和 LLVM 路径。
  找不到配置时检查是否混用预设默认目录与 bootstrap 目录。
  `-DSTAR_PREPARE_ONLY=ON` 只准备工具，`-DSTAR_CONFIGURE_ONLY=ON` 配置并审计后停止。
  同一组合在线预热后可在 `-P` 前加 `-DSTAR_OFFLINE=ON`，缓存不全时需先恢复缺失的依赖。
