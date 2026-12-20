# Star Engine 实施基线

**[决定]** Windows x64 与 macOS arm64 是编辑器和发布游戏的完整支持目标。Windows 仅保证 MSVC（19.40+），Clang/clang-cl、GCC/MinGW 不保证构建；反射仍要求 libclang 18+ 和匹配的 Clang 驱动。macOS 暂仅维护代码兼容性，无实机验收；Intel Mac 尽力支持。后续版本取消 Linux 支持，暂缓 Vulkan，仅维护 Windows 的 D3D12、D3D11 和 macOS 的原生 Metal。

## 长期方向与后续路线

**[决定]** 引擎和游戏逻辑长期使用 C++，当前统一采用 C++23。开发时编辑器加载游戏动态库，发布时游戏与引擎静态链接。当前路线不安排游戏脚本语言或可视化脚本。详见 [ADR-0009](../adr/0009-game-code-iteration.md) 和 [ADR-0017](../adr/0017-build-artifacts.md)。

**[决定]** 按 [ADR-0022](../adr/0022-platform-and-graphics-scope.md) 保留旧代码，后续构建与发布解除对 Vulkan 的依赖。Windows 默认从 D3D12 直接回退到 D3D11。

**[决定]** 将常用操作整合到编辑器右键菜单。层级面板可复制或删除右键点击的物体，检视器可移除右键点击的组件。操作沿用现有命令和撤销机制。编辑器自动避免场景内物体重名，运行时支持按名称查找单个或全部匹配对象，详见[设计参考 §17.4](design-reference.md#editor-actions)。

**[建议]** 先补齐 Windows 图形后端验收，再让独立项目用同一份 C++ 源码完成编辑、调试和发布。随后以可玩的关卡验证玩法工具和渲染能力，用完整游戏验证 SDK 升级与交付。各阶段的依赖、交付物和退出条件见[设计参考 §20](design-reference.md#roadmap)。当前可用流程见 [1.0 教程](../tutorials.md#native)。

## 发布验收

- Windows：C++23、CMake 3.28+、Ninja、MSVC x64。运行本地测试、编辑器、独立 SDK 模块和 Shipping 双示例；分别核对 D3D12、D3D11 与自动回退，不能以回退代替通过。
- macOS：维护 AppleClang、Apple SDK、Metal 分支；有 Apple Silicon 实机后补构建、编辑器、Metal 和游戏包验收。
- 发布引擎保留优化的动态编辑器和 SDK；游戏使用优化的 Shipping 单体。构建入口见[构建指南](../build.md)。

## 按任务阅读

先按附录 C 选相关 ADR。仅在需要接口细节时搜索[设计参考](design-reference.md)：
§1–5 构建和规范，§6–10 核心、反射、场景和资产，§11–15 渲染、物理、音频和 UI，
§16–19 热重载、编辑器、打包和测试。设计目标不等于已验收能力。[建议] 和 [待定] 不视为已确认。
旧阶段报告与排期仅在 Git 历史查阅。

## 附录 C：决策记录（ADR）索引

每条决策的正文位于 [`docs/adr/`](../adr/README.md)，按编号归档。本文档是这些决策的摘要；两者冲突时以 ADR 为准，并同步修正本文档。

| 编号 | 标题 | 决定 | 主要理由 |
|---|---|---|---|
| [ADR-0001](../adr/0001-gameplay-model.md) | Gameplay 模型 | GameObject（可继承）+ ECS；EnTT 只作私有实现 | 兼顾面向对象的易用性与 ECS 的批处理性能 |
| [ADR-0002](../adr/0002-scene-storage-and-hierarchy.md) | 场景存储与层级 | 场景内平级存储（SlotMap + GUID 哈希表），层级用 `Hierarchy` 组件 | 迭代快；变换传播可批量、可并行 |
| [ADR-0003](../adr/0003-graphics-backends.md) | 图形后端 | 后端范围由 ADR-0022 更新，保留统一 RHI | 原生后端设计；D3D11 用于低端回退 |
| [ADR-0004](../adr/0004-shader-language.md) | 着色器语言 | Slang | 一份源码覆盖三个后端；支持模块与泛型 |
| [ADR-0005](../adr/0005-reflection.md) | 反射 | libclang 代码生成器，预留 C++26 反射迁移 | C++23 无静态反射；生成器功能最完整 |
| [ADR-0006](../adr/0006-build-and-dependencies.md) | 构建与依赖 | CMake + Ninja；macOS 系统包优先 + vcpkg 回退；Windows vcpkg；发布构建走 vcpkg 与固定源码依赖 | 开发便利与发布可移植性兼顾 |
| [ADR-0007](../adr/0007-physics.md) | 物理 | Jolt（3D）+ Box2D v3（2D） | 性能与 PhysX 同量级、多核扩展好、原生 macOS 支持、MIT 许可 |
| [ADR-0008](../adr/0008-editor-ui.md) | 编辑器 UI | Dear ImGui docking，RHI 自绘后端 | 开发速度快，三个后端统一 |
| [ADR-0009](../adr/0009-game-code-iteration.md) | 游戏代码迭代 | 引擎与游戏长期使用 C++；开发期动态模块与快照式热重载 | 缩短迭代时间，保留编辑数据并支持失败回滚 |
| [ADR-0010](../adr/0010-cpp-modules.md) | C++ Modules | 第一版不用，保留迁移路径 | 目标平台工具链支持不一致；生成器处理头文件更简单 |
| [ADR-0011](../adr/0011-asset-formats.md) | 资产格式 | 编辑期 YAML + `.meta`，发布期二进制 + pak | 版本控制友好，发布期加载快 |
| [ADR-0012](../adr/0012-network.md) | 网络 | 不内置 | 缩小范围；对象 GUID 与确定性物理为游戏自行实现留出空间 |
| [ADR-0013](../adr/0013-game-ui.md) | 游戏 UI | 自研 retained-mode UI（Yoga + FreeType + HarfBuzz） | 与编辑器、资产系统、本地化深度集成 |
| [ADR-0014](../adr/0014-audio.md) | 音频 | miniaudio | 单文件、宽松许可、目标平台支持 |
| [ADR-0015](../adr/0015-model-import.md) | 模型导入 | fastgltf + ufbx | 体积小、质量高、许可宽松 |
| [ADR-0016](../adr/0016-default-render-pipeline.md) | 3D 默认渲染管线 | Clustered Forward+ | 支持 MSAA 与透明、材质灵活、适合 D3D11 和 TBDR GPU |
| [ADR-0017](../adr/0017-build-artifacts.md) | 构建产物形态 | 独立构建目录：开发版动态库，发布版静态单体 | 热重载需要动态库；发布版需要性能和可移植性 |
| [ADR-0018](../adr/0018-implementation-baseline.md) | 实施基线补充 | 平台验收已由 ADR-0021 替代、Ninja、工程风格、私有 ECS、无损编辑及热重载回滚 | 单人维护，保证兼容性与编辑数据安全 |
| [ADR-0019](../adr/0019-renderer-vulkan-boundary.md) | 渲染器与 RHI 的边界（停止推进） | M4 允许 Renderer 实现单元直接调用 Vulkan；M5 的 ImGui 后端前补齐 RHI 或另立后端化决定 | 先验证渲染与贴图管线，同时记录偏差与退出条件 |
| [ADR-0020](../adr/0020-convex-decomposition.md) | 编辑器凸分解 | CoACD 默认后端，统一接口、参数化 DDC 和可恢复失败 | 场景和运行时消费凸包数据，保留后端替换能力 |
| [ADR-0021](../adr/0021-platform-support.md) | 平台支持范围 | Windows MSVC 必验，macOS 代码支持，Linux 条款由 ADR-0022 替代 | 区分目标与实测 |
| [ADR-0022](../adr/0022-platform-and-graphics-scope.md) | 后续版本的平台与图形后端 | 取消 Linux，暂缓 Vulkan，Windows 使用 D3D12 → D3D11，macOS 使用 Metal | 集中维护和验收资源 |
