# Windows x64 构建与测试

> 本页记录旧版构建流程。后续版本暂缓 Vulkan，验收范围见[实施基线](architecture/implementation-plan.md)。

本指南沿用验收使用的 MinGW-w64 x64、vcpkg、Ninja 和 CMake。在仓库根目录打开 PowerShell。确认 `g++.exe`、`cmake.exe`（3.28 或更新版本）和 `ninja.exe` 可从 `PATH` 找到，`VCPKG_ROOT` 指向包含 `scripts/buildsystems/vcpkg.cmake` 的 vcpkg 安装目录。

1.0 编辑器、SDK 和单体游戏请按[完整构建指南](build.md)构建。下方分项命令供历史验收参考。新构建优先使用[跨平台依赖入口](architecture/dependency-bootstrap.md)。MinGW 示例可执行 `cmake -DSTAR_PRESET=win-shipping -DSTAR_SET=game -DSTAR_MINGW=ON -DSTAR_PACKAGE=ON -P tools/bootstrap.cmake`。本页历史验收中的混合前缀和未锁定发布配置仅用于解释旧报告，当前 Profile 和 Shipping 会拒绝这些配置。

## 配置和构建

```powershell
git submodule update --init --recursive

$buildDir = 'build/windows-dev'
$triplet = 'x64-mingw-dynamic'
$gcc = (Get-Command g++.exe).Source
$cmakeArgs = @(
    "-DCMAKE_CXX_COMPILER=$gcc"
    "-DVCPKG_TARGET_TRIPLET=$triplet"
    '-DVCPKG_HOST_TRIPLET=x64-mingw-static'
    '-DSTAR_TEST_WINDOWS_VULKAN=OFF'
)
cmake --preset win-dev -B $buildDir @cmakeArgs
cmake --build $buildDir
```

EnTT 3.14.0 和 rapidyaml 由 Git 子模块提供。Windows 预设从 `VCPKG_ROOT` 选择工具链，vcpkg 在配置时按根目录清单安装其他依赖。产物位于 `$buildDir/bin` 和 `$buildDir/lib`。编译器或 triplet 变化时，为新配置选用独立的构建目录。

| 预设 | vcpkg 目标 triplet | 运行时依赖目录 |
| --- | --- | --- |
| `win-dev` | `x64-mingw-dynamic` | `vcpkg_installed/x64-mingw-dynamic/bin` |
| `win-debug` | `x64-mingw-dynamic` | `vcpkg_installed/x64-mingw-dynamic/debug/bin` |
| `win-profile`、`win-shipping` | `x64-mingw-static` | vcpkg 依赖静态链接 |

切换预设时修改配置命令中的 `--preset`、`$buildDir` 和 `$triplet`。Debug 与 Development 使用共享 SDL3，使 Platform 和输入测试共用同一个 SDL 事件队列。

## 运行测试

在同一个 PowerShell 中，先按上表把该构建的依赖 DLL 目录加入 `PATH`。以下命令对应 Development。

```powershell
$depsBin = (Resolve-Path "$buildDir/vcpkg_installed/$triplet/bin").Path
$env:Path = "$depsBin;$env:Path"
ctest --test-dir $buildDir --output-on-failure
```

列出、筛选或重跑测试时使用以下命令。

```powershell
ctest --test-dir $buildDir -N
ctest --test-dir $buildDir -R '^core-tests$' --output-on-failure
ctest --test-dir $buildDir --rerun-failed --output-on-failure
& "$buildDir/bin/star-hello-window.exe" --frames=3
```

## 启用反射生成器测试

使用 LLVM 的 libclang 头文件、x64 导入库和对应版本的 Clang 驱动。下面假定 `clang.exe` 来自 LLVM 安装的 `bin` 目录。如果 `Get-Command` 返回的是包管理器的 shim，将 `$llvmBin` 改为实际目录。

```powershell
$llvmBin = Split-Path (Get-Command clang.exe).Source
$llvm = Split-Path $llvmBin
$env:Path = "$llvmBin;$env:Path"
$reflectionArgs = @(
    "-DSTAR_LIBCLANG_INCLUDE_DIR=$llvm/include"
    "-DSTAR_LIBCLANG_LIBRARY=$llvm/lib/libclang.lib"
    "-DSTAR_CLANG_DRIVER=$llvmBin/clang.exe"
)
cmake -S . -B $buildDir @reflectionArgs
cmake --build $buildDir
ctest --test-dir $buildDir -R '^(reflection-tests|serialization-tests|generated-reflection.*)$' --output-on-failure
```

配置找不到 libclang 时，CMake 会跳过 StarHeaderTool 及两项 `generated-reflection*` 测试。用 `ctest -N` 确认它们已注册。

## 启用 Vulkan 专项验收

在具有 Vulkan 1.3 GPU 和可用桌面的会话中运行。将 `slangc.exe` 和 `spirv-val.exe` 加入 `PATH`，并确认 Vulkan 加载器能发现 `VK_LAYER_KHRONOS_validation`。使用便携验证层时，可在当前 PowerShell 中将 `VK_LAYER_PATH` 指向其清单目录。

```powershell
$vulkanArgs = @(
    '-DSTAR_TEST_WINDOWS_VULKAN=ON'
    "-DSTAR_SLANGC=$((Get-Command slangc.exe).Source)"
    "-DSTAR_SPIRV_VAL=$((Get-Command spirv-val.exe).Source)"
)
cmake -S . -B $buildDir @vulkanArgs
cmake --build $buildDir
ctest --test-dir $buildDir -L windows-vulkan --output-on-failure
```

开启选项后，完整 CTest 也会运行 `windows-vulkan-rhi` 和 `windows-vulkan-present`。若构建生成了前向渲染样例，
`windows-vulkan-forward` 会在同步验证下渲染三帧，并将 PPM 写到构建目录的 `tests/`。

## 运行渲染样例

同时启用资产管线和 Slang 的构建会生成 `bin/star-vulkan-forward.exe`。它离屏渲染静态模型并写出 PPM，默认读取构建目录中的 `forward-scene.obj`。

```powershell
& "$buildDir/bin/star-vulkan-forward.exe" forward-scene.obj fixed-scene.ppm 30
& "$buildDir/bin/star-vulkan-forward.exe" MetalRoughSpheresNoTextures.glb metal-rough-values.ppm 30 --front
```

`--material=` 指定材质文件，`.smdl` 参数按派生数据路径加载模型。

## 运行编辑器

具有 Vulkan 1.3 GPU 的 Windows 桌面会话可运行 `star-editor.exe`。开发配置需启用编辑器构建并能找到 `slangc.exe`，运行时沿用上文的依赖 DLL 路径。以下命令启用 Vulkan 同步验证并保存一张界面截图。

```powershell
$editor = (Resolve-Path "$buildDir/bin/star-editor.exe").Path
$env:VK_LAYER_VALIDATE_SYNC = '1'
& $editor --vulkan --validation --frames=120 --screenshot=editor.ppm
```

日常编辑时可省略 `--frames`。传入 `--project=<文件.starproject>` 以打开项目，或用 `--single-window` 将面板限制在主窗口内。`View > Reset Layout` 可恢复默认停靠布局。

同时设置 `STAR_TEST_WINDOWS_VULKAN=ON` 和 `STAR_TEST_VULKAN=ON` 可运行 Windows Vulkan 专项及通用 Vulkan 场景和三角形样例测试。

## 验证 D3D12 可采样渲染目标

按[完整构建指南](build.md)构建 Windows x64 Development full。配置时启用 `STAR_BUILD_D3D12`、
`STAR_TEST_D3D12`、测试和原生示例。需要支持 Shader Model 6.6 的硬件、桌面会话及程序旁的
`D3D12/D3D12Core.dll`。在构建目录运行 `ctest -L d3d12 --output-on-failure -V`。
`sprite-d3d12` 上传 3×2 图案，经过两次带深度目标的绘制后逐像素核对回读结果。
应用测试检查显式 `--d3d12` 和默认启动的 `RHI=d3d12 tier=Modern`、适配器、帧数与退出码，
并将编辑器截图写入构建目录的 `tests/editor-d3d12-*.ppm`。

编辑器和示例在两个 Direct3D 后端共用 DXBC 着色器。选择这组着色器时检查
`Capabilities::supportsDxbc`，`basic` 只表示能力档位。D3D12 原有的 DXIL 路径仍用于计算和间接绘制。

## 运行 D3D11 Basic

在 Windows x64 使用支持 DXBC 的 Slang 和 Windows SDK。编辑器需要 `STAR_BUILD_EDITOR=ON`。
两个原生示例需要 `STAR_BUILD_SAMPLES=ON`、`STAR_BUILD_PHYSICS=ON` 和 `STAR_PORTABLE_SAMPLES=OFF`。
Shipping 打包另需单体构建、运行库目录和许可文件。
启用 D3D12 时将 Agility 许可加入 `STAR_SAMPLE_LICENSE_FILES`，输出到新的 `STAR_SAMPLE_PACKAGE_DIR`。

在相应构建目录的 bin 下运行以下命令。省略后端参数将按 D3D12、Vulkan、D3D11 顺序尝试。
显式选择仅尝试指定后端。
若日志显示 `RHI=d3d11 tier=Basic`，再核对帧数和退出码。SDL 便携版无法用于此项验收。

```powershell
./star-editor.exe --d3d11 --frames=120 --screenshot=editor-basic.ppm
./star-platformer.exe --d3d11 --frames=12
./star-push-boxes.exe --d3d11 --demo --frames=300
```

在对应构建根目录运行 `ctest -R d3d11 --output-on-failure`。应用测试在临时副本中省略 Agility SDK，
通过无效 Vulkan 驱动清单验证回退到 D3D11，再用 SDL 虚拟视频驱动检查三个后端都失败时的诊断与退出码。
开启 `STAR_TEST_WINDOWS_VULKAN` 或 `STAR_TEST_VULKAN_APPLICATIONS` 还会检查仅 D3D12 不可用时回退到 Vulkan。

### Development 应用后端验收

在支持三个后端的 Windows 桌面上，从仓库根目录复用已配置的 MSVC Development full 构建树。
应用检查不要求 Vulkan 验证层或 `spirv-val`。需要 Vulkan 专项验证时另开 `STAR_TEST_WINDOWS_VULKAN`。

```powershell
$dev = 'build/win-dev-x64-windows-full'
cmake -S . -B $dev -DSTAR_TEST_D3D12=ON -DSTAR_TEST_VULKAN_APPLICATIONS=ON
cmake --build $dev
ctest --test-dir $dev -V -R '^star-(editor|platformer|push-boxes)-(d3d12|vulkan|d3d11)$'
```

九项测试各显式运行 12 帧，核对实际 RHI、档位、适配器日志、完成帧数和退出码。
D3D12 测试另查默认启动，D3D11 测试包含回退和失败路径。三个应用均将同帧绘制重放到离屏纹理，
截图保存在构建树的 `tests/<editor|platformer|push-boxes>-<backend>-<mode>.ppm`。
脚本检查尺寸、数据长度和画面是否为纯色，跨后端对照时还应检查字体、场景视口、角色和关卡。

显式启动编辑器时，Windows 测试构建用 `--verify-lifecycle` 打开 Starter，重开场景并缩放窗口各三次，
检查旧文档释放、视口纹理句柄失效、交换链尺寸、字体图集和视口绘制。两个原生示例用 `--check-input`
向 SDL 队列注入 D 键按下及松开事件，以固定步长验证动作绑定和角色移动。该检查不能覆盖物理键盘或手柄。
可在构建目录复现单项检查。

```powershell
./bin/star-platformer.exe --d3d12 --check-input --frames=12 --screenshot=platformer.ppm
./bin/star-push-boxes.exe --vulkan --check-input --frames=12 --screenshot=boxes.ppm
```

### Shipping 示例包

在 Shipping 构建目录运行
`cmake --build . --target StarWindowsSampleKit`，将两个 ZIP、哈希文件和脚本复制到同一目录，
在该目录用 PowerShell 7 运行 `./verify_windows_samples.ps1 -RequireHashes -CheckD3D11`。
在支持三个后端的机器上追加 `-CheckD3D12 -CheckVulkan -CaptureDirectory ./captures`。
脚本在解压副本中检查实际后端、输入、截图、自动回退、指定后端不可用、全部失败及缺失 Pak 的诊断，
将逐项日志和成功运行的 PPM 放入指定目录。省略 `-CaptureDirectory` 时从输出中的临时目录获取结果。
保留完整日志和驱动信息。

编辑器视口及这两个示例经 RHI 绘制。单独的 `ForwardRenderer` 实现仍直接依赖 Vulkan，
这些测试不覆盖其跨后端移植。[ADR-0019](adr/0019-renderer-vulkan-boundary.md) 仍为提议。
