# Star Engine 跨平台第三方依赖方案

2026-12-16 · 评审稿 · 基于 `b315284`

本文保留最初的设计与验收目标。当前支持的命令见[依赖构建入口](dependency-bootstrap.md)，实际覆盖范围及未验证项见[分阶段报告](../progress/dependencies/README.md)。未列入验收结果的设计项仍为建议。

## 1. 目标和现状

**[决定]** 遵循[实施方案 §2、§4、§18、§19](../architecture/implementation-plan.md)、[ADR-0006](../adr/0006-build-and-dependencies.md)、[ADR-0017](../adr/0017-build-artifacts.md) 和 [ADR-0018](../adr/0018-implementation-baseline.md)。引擎、工具和独立游戏使用 CMake 3.28+、单配置 Ninja、C++23 和本地 CTest。开发使用动态模块，Profile 和 Shipping 使用静态单体。平台 SDK 和后端运行库单独处理。

第一项验收是全新克隆在具备平台先决条件的机器上，不借用其他构建目录，能生成编辑器和两个可运行的游戏包。第二项是能解释每个构建实际使用了哪些库、来自哪里、如何链接、随包交付了什么。目标是可复现依赖选择，不承诺跨机器二进制逐字节相同。

| 当前可复核的事实 | 要消除的风险 |
| --- | --- |
| [现有预设](../../CMakePresets.json)只有 Windows 基础预设指定 vcpkg toolchain，发布开关只提示部分缺失条件 | 发布构建可能发现系统包或沿用旧缓存 |
| M10 本地验收缓存通过 CMAKE_PREFIX_PATH 同时引用 M4、M8、M9 安装树 | 新机器无法用相同输入重建，静态、动态及配置来源难追溯 |
| 三个 [overlay port](../../cmake/vcpkg-ports) 要求静态库，开发期 SDL3 要让多个模块共享事件队列 | 全局强制所有包同一种链接方式会破坏部分组合 |
| 本机两个 M10 Windows ZIP 都含 SDL3、xxHash、D3D12MA 和 MinGW DLL，许可目录仅有 Star、Agility、SDL3、xxHash | 单体构建仍有外部运行库，扫描 DLL 无法覆盖静态库及内置源码 |
| 部分链接项带 d 后缀 | 应检查实际导入配置、编译选项和文件路径，不能据文件名判错 |

以上来自现有工程及历史产物。下文的检查尚未在三平台执行。

## 2. 平台和配置矩阵

保留现有 `win|linux|mac` × `debug|dev|profile|shipping` 共 12 组同名配置、构建、测试预设。各自独立目录，正式验收采用原生构建。下表开发 triplet 名为建议，发布 triplet 沿用 §4.3。

| 目标 | 本机要求 | Debug / Development | Profile / Shipping |
| --- | --- | --- | --- |
| Windows 10 1909+ / 11 x64 | MSVC 19.40+、Windows SDK | star-x64-windows-dev，vcpkg，动态 CRT，SDL3 共享 | x64-windows-static-md，静态第三方库、默认 /MD，按项目设置部署 VC 运行库 |
| Linux x64，glibc 2.35+ | GCC 14+ 或 Clang 18+，固定标准库，X11、Wayland 和 Vulkan 开发环境 | 合格系统包优先，缺口用 star-x64-linux-dev | x64-linux，固定本地容器和工具链，记录镜像摘要与 sysroot |
| macOS 13+ arm64 | AppleClang 16+、Apple SDK、按需 Metal 工具 | 合格系统包优先，缺口用 star-arm64-osx-dev | arm64-osx，引擎和所有 port 的部署目标均为 13.0，检查实际 Mach-O |

- 开发 triplet 从对应平台配置派生。SDL3 在动态模块之间共享。CoACD、msdfgen、ozz 强制静态，供共享模块使用的静态对象在适用平台启用 PIC。按 port 区分链接策略，检查最终生成的库类型。若分配器需要跨模块共享，统一经 Core 入口分配和释放。
- Windows 默认 MSVC，clang-cl 和已有 MinGW 流程分别保留独立编译器、triplet、缓存和运行库清单。MinGW 单独验证共享 SDL3、静态 mimalloc 和 GCC 运行库，不能替代 MSVC。可选 /MT 要重建全套依赖。Intel Mac 独立 x64 目录，尽力支持。
- Linux 容器应能提供所需 C++23 工具链，同时满足目标 glibc。先验证实施方案中的 sniper 候选镜像及编译器组合，再锁镜像摘要。检查 GLIBC、GLIBCXX、CXXABI 符号要求和最低环境启动结果，不能只看容器名称。macOS 将部署目标同时传给 CMake 和 vcpkg，必要时在仓库 overlay triplet 固化，检查所有随包库的最低系统版本。
- 分开记录 host 与 target triplet。代码生成、着色器编译、Cook 在宿主执行。交叉编译和 universal 包另行验证，不计入三平台原生验收。

## 3. 每类信息只维护一次

| 位置 | 职责 |
| --- | --- |
| [vcpkg.json](../../vcpkg.json) 与 [vcpkg-configuration.json](../../vcpkg-configuration.json) | port、feature、版本约束、overrides、registry baseline、overlay 入口。迁移初期保持 d5ec528843d29e3a52d745a64b469f810b2cedbf |
| [.gitmodules](../../.gitmodules)、Git 索引与 [third-party](../../engine/source/third-party) | 子模块 URL 和固定提交，直接内置源码的上游版本、文件摘要及许可 |
| 建议新增 cmake/dependencies/catalog.json | 每项记录稳定 ID、使用模块、平台、feature、来源策略、兼容范围、包名及目标别名、链接约束、是否随包、许可路径和例外原因。引用清单中的版本，不手抄整套版本表 |
| 建议新增 cmake/dependencies/tools.lock.json | 按宿主 OS 和架构记录工具版本、来源、归档摘要、入口和配套文件，另锁 vcpkg 仓库提交和工具版本。系统 SDK 记录允许范围及发布实测版本 |
| [Dependencies.cmake](../../cmake/Dependencies.cmake)、拟增 cmake/triplets/ | 统一解析依赖、创建内部目标、配置映射、验证来源。模块 CMake 只声明消费关系 |
| 每个构建目录的 dependencies/ | 生成 resolved.json、工具版本、安装计划、最终链接记录、运行库和许可清单。只在本地生成，发布报告附脱敏结果 |

baseline 规定默认版本基准，其他约束可能抬高实际版本。首次通过验收的每组正式发布配置导出按平台和功能区分的参考清单，记录直接和传递 port 的实际版本、port-version、features、源码身份及补丁摘要。提交规范化参考清单供差异审查，排除机器路径和时间戳。它只用于比对，版本修改仍回到原始清单。工具、SDK、编译参数和 ABI 另录到构建报告。

## 4. 依赖归属与裁剪

以下为目标策略。SYSTEM_THEN_VCPKG 只在 Linux/macOS 开发配置中探测系统包。Windows 和发布配置将其收紧为 VCPKG_ONLY。VENDORED 在所有平台使用相同固定源码。

| 依赖 | 消费方和启用条件 | 获取与约束 |
| --- | --- | --- |
| SDL3 3.2+ | Platform、RHI、编辑器及应用 | SYSTEM_THEN_VCPKG。按后端检查 Vulkan 能力，多个模块共用一份事件状态 |
| xxHash、Zstd、LZ4 | Reflection、Asset、资产工具 | SYSTEM_THEN_VCPKG。统一解析 xxHash，检查哈希、Pak 互读及损坏输入 |
| mimalloc | Core | SYSTEM_THEN_VCPKG。建议 auto、required、off 三态，开发 auto 允许明确记录系统分配器，发布锁定选择，required 缺失即失败 |
| GLM、doctest | Push Boxes、测试候选 | GLM 移至实际使用的示例 feature，核实全仓无消费者后移除 doctest 清单项，保留 CTest |
| Vulkan-Headers、volk、VMA | Windows / Linux Vulkan | SYSTEM_THEN_VCPKG。连同 SDL3 Vulkan feature 一起选择，检查 API、volk 修订和 VMA 编译，驱动由目标环境提供 |
| DirectX-Headers、Agility SDK、D3D12MA | Windows D3D12 | VCPKG_ONLY。保留 overlays 之外的现有 overrides，核对 SDK 导出版本与 Core DLL，调试层仅开发使用 |
| Box2D、Jolt | physics | VCPKG_ONLY。统一精度、RTTI、ISA 和线程配置，检查 2D 与 3D 物理 |
| fastgltf、传递的 simdjson | asset-pipeline | VCPKG_ONLY。仅导入工具使用，检查 glTF 及非法输入 |
| CoACD、CDT | asset-pipeline 且 convex-decomposition | VCPKG_ONLY。保留 CoACD overlay 与 CDT 固定提交、两个摘要及许可 |
| ozz-animation | skeletal-animation | VCPKG_ONLY。保留 overlay 和导出补丁，Runtime 只链接播放库，离线构建器归资产工具 |
| Yoga、msdfgen-core | game-ui | VCPKG_ONLY。保留 msdfgen 精简静态端口 |
| FreeType、HarfBuzz | game-ui | SYSTEM_THEN_VCPKG。成组检查 FreeType 支持和传递依赖，运行字形布局与光栅化测试 |
| EnTT | Scene | VENDORED，固定 3.14.0 子模块，私有头文件，游戏 SDK 不暴露 EnTT |
| rapidyaml、c4core 及递归依赖 | Core、Serialization | 建议沿用 VENDORED 0.15.2，与 ADR-0018 实施记录一致。附录 A 标注 VCPKG_ONLY，后续单独评审文档差异，不同时链接两份解析器 |
| Dear ImGui docking、ImGuizmo | EditorUI | VENDORED，分别保留子模块和源码。单独登记 UI 测试与示例引用的 DroidSans.ttf，避免关闭编辑器后隐式缺字体 |
| miniaudio、stb_image、ufbx | Audio、AssetPipeline | VENDORED，保留单实现单元和对象库，后两者仅导入时使用 |
| metal-cpp | macOS RHI | VENDORED，固定与 Apple SDK 组合验证的子模块 |
| D3D11、DXGI、D3DCompiler、D3D12、Metal、Foundation、QuartzCore、线程及系统加载库 | 对应系统和后端 | 平台 SDK，按目标系统查找，列明系统提供项与可再分发项 |

继续使用已有六组 vcpkg features。新增建议的 Vulkan 和示例数学 feature 时同步迁移 SDL3、Vulkan 三件套、GLM 和消费目标。基础清单只保留所有配置共同需要的包。将资产管线、编辑器、样例和测试分别控制。提供最小运行时、完整开发、发布游戏、宿主工具四组已验证选项组合，复用同一套平台预设。

明确区分“已编译后端”和“运行时选择”。完整 Windows 验收要求三后端构建成功，Linux 要求 Vulkan，macOS 要求 Metal。显式请求的后端缺包必须失败。运行时设备能力不足时仍按引擎策略回退，记录实际 RHI。仅 D3D11 的裁剪构建必须能够在没有 Vulkan 依赖时完成。

## 5. 从新机器到首次构建

**[建议]** 只要求预装 Git、CMake、Ninja、平台编译器和 SDK。Linux 另列容器运行环境、窗口系统开发包和驱动。对需要安装权限或接受条款的工具，给出缺项和安装说明，不自动改系统。用跨平台 CMake 脚本作为统一入口，保留现有原生预设。以下是调用示例，平台先决条件和功能组合见入口文档。

```sh
cmake -DSTAR_PRESET=win-dev -DSTAR_SET=full -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=linux-shipping -DSTAR_SET=game -P tools/bootstrap.cmake
cmake -DSTAR_PRESET=mac-profile -DSTAR_SET=game -P tools/bootstrap.cmake
```

每行在对应主机单独运行。脚本默认执行准备、配置、构建与 CTest，可指定只准备、只配置、打包或离线复验。保留原有手动开发入口。拟议流程如下。

1. **先检查环境。** 检查 Git 工作区、递归子模块提交、编译器、架构、SDK、磁盘空间和所选功能。缺少的子模块按索引初始化，发现本地修改或提交不符时停止并列出路径。只读检查已有 vcpkg，版本不匹配就在项目专用目录准备固定版本，绝不重置全局安装。
2. **准备宿主工具。** 使用平台自带工具或锁定来源的归档，下载到临时文件，校验摘要后再解压，验证版本和执行架构。按主机隔离缓存，不写全局 PATH。缓存命中仍验摘要，损坏只隔离对应条目。无官方适配二进制时采用固定源码配方，暂时无法构建则报告该组合未支持。
3. **选择依赖。** 从相同的 preset 和选项定义生成一次构建请求，含工具链、功能开关、目标架构和 ABI。先运行下节的独立探测，生成选择结果。安装计划与正式 CMake 配置读取同一请求，选项冲突立即报错。
4. **配置。** 脚本通过子进程环境传入 VCPKG_ROOT，调用对应的 cmake --preset，传入唯一构建目录及请求文件。在第一次 project() 前设置 toolchain、host/target triplet、manifest 目录、overlay 和 feature。预设中的 toolchainFile 优先级需与脚本一致，移除互相覆盖的设置。发布预设直接调用时缺少有效工具链或者锁定输入也应失败。
5. **构建与测试。** 用同一绝对构建目录执行 cmake --build 和 ctest --test-dir，避免自定义 -B 后误用指向默认目录的构建预设。开发构建自动部署依赖 DLL 或设置局部运行路径。独立游戏读取匹配的 StarEngineConfig.cmake，校验 ABI 和功能集。
6. **发布。** 先用宿主工具构建反射代码、着色器和 Pak，记录格式版本、工具摘要及目标 RHI。目标游戏消费这些产物，拒绝缺失或不匹配的数据。关闭编辑器、导入器和离线动画构建器，执行安装、扫描、许可汇总及解压启动测试。

宿主工具也要按功能验收。StarHeaderTool 同时检查 clang-c 头、libclang、clang 驱动和 resource directory，运行一个最小反射样例。Slang 按目标生成 SPIR-V、DXBC、DXIL 或 Metal，分别检查 spirv-val、D3DCompiler、DXC 配套文件和 Apple 离线编译工具。对发布产物要求实际编译测试，不能仅用版本命令替代。只消费预生成数据的游戏机器不要求安装这些工具。

## 6. 解决系统包、vcpkg 和传递依赖冲突

**[建议]** 首次落地优先保证来源可靠。Windows、Profile、Shipping 直接使用现有根清单和选中的 features。Linux/macOS 开发环境增加独立探测步骤，避免一次 project() 内切换工具链。

1. 用独立临时 CMake 工程，在尚未加载 vcpkg 的环境下仅探测 SYSTEM_THEN_VCPKG 项。允许指定的系统前缀和 SDK，排除旧 build、无关包注册表及继承的开发路径。检查版本、架构、必需 API、链接类型和最小编译链接样例。记录候选配置文件和拒绝原因。仅有头文件或版本无法判定时，按目录规定验证，不能证明兼容则回退。
2. 在构建目录生成开发专用派生 manifest，从根清单选择启用项，去掉已由系统满足的直接包，保留必要的 overrides、baseline 和 overlay，处理相同包的多项 feature 声明。生成文件不进 Git。先检查安装计划，再以实际解析图复核。若 vcpkg 传递依赖重新引入同一库，将共享它的相关依赖组整体切回 vcpkg，重新求解。每轮只减少系统候选，最终可收敛到整个依赖组由 vcpkg 提供。
3. 正式配置只导入选定来源。系统包绑定已验证的包目录或显式导入目标，vcpkg 包限制在本次安装树。递归核对导入目标实际路径、包含目录、链接接口和最终链接行。系统 SDK 单独允许。不要全局禁用系统搜索而导致找不到编译器、线程库或框架。对无法可靠隔离的系统包组回退并报告原因。
4. 对使用 pkg-config、Find 模块或裸库路径的包适配同一套检查。统一提供内部目标，例如 StarDeps::SDL3 和 StarDeps::xxHash，模块默认 PRIVATE 消费。保留实际第三方目标的编译定义与传递依赖。不向 SDK 暴露 EnTT。静态 SDK 的私有链接依赖可能仍需消费者解析，用独立游戏的安装树构建验证导出目标。
5. 发布配置禁止自动退回系统第三方库、手动历史前缀和未登记 DLL。配置时校验实际 toolchain、baseline、triplet、port 来源、版本和链接策略。若绕过预设显式关闭 STAR_SHIPPING_DEPS、关闭单体或启用编辑器进入发布目标，给出冲突项并停止。开发缺包时也不能静默关闭用户显式启用的功能。

### 配置、缓存与离线

- 导入库默认 Debug 对 Debug，Development、Profile、Shipping 对 Release。对只有 NOCONFIG 的库按实际属性验证，对纯头文件目标免除二进制检查。对配置不匹配的库给出目标、期望配置、实际路径和修复方式。核对 Windows CRT、迭代器调试级别、Linux 标准库 ABI、架构、指令集、RTTI 和异常边界。用目标属性及生成后的实际命令复核，避免仅按文件名推断。
- 构建目录按预设、功能集及工具链指纹区分。指纹包含编译器、SDK、架构、标准库、CRT、triplet 内容、来源选择、工具锁、清单、补丁和子模块提交。输入改变时新建目录或要求显式重新配置，不删除旧产物。安装树独立，源码下载缓存和 vcpkg 二进制缓存可共享，由 vcpkg 的 ABI 规则决定包复用。
- 在线预热递归子模块、vcpkg registry 历史和工具、所有 port 源码、宿主工具以及容器镜像。离线包记录索引及摘要，分平台创建。用断网的新构建目录复验，缺失时一次列出未缓存项。二进制缓存只能加速，不可替代无缓存源码构建。仅使用受信缓存，日志去除凭据与个人路径。

## 7. 打包及可追溯性

扩展现有 [Windows 打包脚本](../../cmake/PackageWindowsGame.cmake)和 [Unix 打包脚本](../../cmake/PackageUnixGame.cmake)。从安装目录生成交付包，先枚举 EXE、共享库、插件的递归动态依赖，再合并显式加载清单、静态链接记录和资产清单。未解析库、同名不同来源、错误架构、越界路径或开发工具泄漏都应阻止打包。

| 平台 | 部署规则 | 验证 |
| --- | --- | --- |
| Windows | 允许系统 DLL 和驱动，登记 VC 运行库部署方案；使用 Agility 时带 D3D12/D3D12Core.dll，排除调试层 | 检查 PE 导入、延迟加载和显式加载项，在无 SDK、无开发 PATH 的机器启动 |
| Linux | 仅带登记的必要 .so，主程序使用 $ORIGIN/lib，库自身按需要设置 $ORIGIN，避免携带宿主 glibc、动态加载器或 GPU 驱动 | 检查 ELF 的 NEEDED、RUNPATH、符号版本，在最低环境分别跑 X11 和 Wayland |
| macOS | .app 内按需放入 Contents/Frameworks，修正 @rpath 和 @loader_path，排除 Homebrew 绝对路径 | 检查 Mach-O 架构、系统版本和加载命令，先完成依赖修改再签名，在 Apple Silicon 上从 Finder 启动 |

按最终目标生成以下文件，运行时和工具链分开登记。

- **resolved.json** 记录包名、用途、来源策略、实际来源、版本、哈希、feature、triplet、配置、目标和传递边。仅内部报告保留必要的机器诊断信息。
- **runtime-files.json** 记录包内相对路径、摘要、所属组件和加载方式。显式记录系统提供项、插件、字体、着色器和 Agility 等额外资产。
- **ThirdPartyLicenses.txt 与 Licenses/** 汇总随包组件原始许可及必要声明。来源包括 vcpkg 的 share 目录、子模块、内置源码、工具链运行库及资产。缺少来源、缺失文本或不明确的再分发条件进入人工复核，未解决前不发布。动态库扫描不足以判断静态库和头文件归属。
- **可选 SPDX 清单** 从相同解析结果导出。每次升级对比新增、移除、版本、补丁、允许的动态库和许可变化。引擎 SDK、编辑器、游戏分别生成，避免将仅构建时使用的依赖计入游戏。

## 8. 实施顺序与合并条件

建议每阶段一个独立 PR，附检查报告、失败样例、未测平台和回退方法。先记录现状，再逐步启用强制检查。下表是验收目标，实际结果以各阶段报告为准。

| 阶段 | 改动 | 合并前必须可复核的结果 |
| --- | --- | --- |
| 1 盘点 | 建立目录、输入校验和实际依赖报告，保留旧查找行为 | 两个现有 Windows 构建可解释混合来源，检测未登记包和失效许可路径 |
| 2 首次安装 | 固定宿主工具、vcpkg、预设和 triplet，构建目录隔离 | 新克隆不依赖历史目录，错误架构、工具摘要或基线立即失败，保留 MinGW 独立流程 |
| 3 来源统一 | 实现独立系统探测、派生清单、内部目标和链接检查 | Linux/macOS 系统包命中、缺包、旧版、传递冲突四种场景均有记录；发布拒绝注入外部库 |
| 4 功能裁剪 | 重组 features，移除确认无用的声明，分开宿主工具与目标游戏 | 最小运行时、完整开发、纯 D3D11、独立游戏消费、关闭编辑器后游戏 UI 均通过相关测试 |
| 5 发布约束 | 严格配置映射、运行库扫描、许可汇总 | 故意缺 DLL、错误 CRT、错误 RPATH、遗漏许可均能阻断；两款游戏包可解压启动 |
| 6 三平台验收 | 固定已验证的参考清单和复现文档，移除旧路径 | 12 组预设有本地结果，三平台干净机器验收、离线复验和升级回退演练完成 |

阶段按可独立验收的范围拆分。没有对应硬件时保留未验证状态，不能据此宣布三平台完成。迁移中保留旧开发流程以复现问题，发布阶段不允许以旧流程绕过检查。升级时把版本、补丁、工具摘要、许可和参考清单放在同一变更中；失败时恢复上一组已验输入，在对应隔离目录复建，不覆写共享安装树。

### 最终验收记录

1. 每个平台记录系统、CPU 架构、编译器、SDK、容器摘要、triplet、实际包来源、GPU 与驱动。四个配置分别执行配置、构建及 CTest，列明用例数、跳过原因和失败日志。
2. Debug / Development 验证编辑器启动、SDL 事件跨模块共享、独立游戏模块加载与热重载、资产导入、UI 字形、物理、动画、Pak 互读和失败路径。Profile / Shipping 验证单体链接、无编辑器依赖、游戏资源查找和两个样例的运行结果。
3. Windows 验证 D3D12、Vulkan、D3D11 Basic 显式选择以及回退。Linux 验证 Vulkan 的 X11 和 Wayland。macOS arm64 实机验证 Metal。以实际后端日志判定，回退单记。
4. 另做污染测试和恢复测试。注入旧包、错误缓存、缺失子模块、错误动态库、损坏归档和错误 ABI，核对失败信息。空缓存在线构建与预热后离线构建对比依赖版本、来源和包内文件清单。

## 9. 评审时需要确认的事项

- **[待定]** 首次安装是否采用项目私有缓存和显式 CMake 脚本。推荐采用，允许复用通过验证的现有安装，不修改全局开发环境。
- **[待定]** rapidyaml 附录条目是否统一为固定源码。推荐沿用当前递归子模块，并在确认后同步架构清单。
- **[待定]** 三平台宿主工具精确版本、摘要、Linux 镜像摘要及可再分发文件清单。根据第一阶段实测填写，不能把历史机器上的路径当成版本锁。

## 参考资料

- [vcpkg 与 CMake 集成](https://learn.microsoft.com/en-us/vcpkg/users/buildsystems/cmake-integration)说明工具链与首次 project() 的执行顺序。
- [vcpkg 版本解析](https://learn.microsoft.com/en-us/vcpkg/users/versioning)说明 baseline、最小版本约束和 overrides 的关系。
- [vcpkg triplet 变量](https://learn.microsoft.com/en-us/vcpkg/users/triplets)说明按 port 选择库链接方式和 CRT。
- [CMake 导入配置映射](https://cmake.org/cmake/help/latest/prop_tgt/MAP_IMPORTED_CONFIG_CONFIG.html)用于自定义配置与第三方构建配置对齐。
- [CMake 3.28 文件命令](https://cmake.org/cmake/help/v3.28/command/file.html#get-runtime-dependencies)说明安装阶段递归查找运行库的方法及平台差异。
