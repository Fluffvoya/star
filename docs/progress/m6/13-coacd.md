# M6 阶段 13 CoACD 凸分解

- 日期：2026-12-04
- 实现分支：`feat/m6-coacd`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，CoACD 1.0.14

## 交付

- [ADR-0020](../../adr/0020-convex-decomposition.md) 确认 CoACD 为编辑器默认凸分解后端。`Star::AssetPipeline` 暴露独立的网格、设置、结果及后端接口。集成固定版本的 [CoACD](https://github.com/SarahWeiii/CoACD/tree/1.0.14) 和 [CDT](https://github.com/artem-ogre/CDT/tree/ec03b309fd18102ab1da069f2edf3b37be5d1fb3)，由 vcpkg overlay port 静态构建。
- 设置支持凹度阈值、凸包及顶点上限、采样、搜索参数与随机种子。网格字节、设置、后端身份与格式版本决定 DDC 键，缓存条目带校验值。损坏条目重算，失败返回分类错误且保留已有产物。
- 启用 `STAR_BUILD_PHYSICS` 时，新配置默认启用 `STAR_BUILD_COACD`。仅资产管线使用该依赖，运行时可独立构建。

## 验证

- 通过新 overlay port 构建并安装 Debug 与 Release 静态包。`asset-pipeline-tests` 用真实 CoACD 分解闭合的 L 形棱柱，并验证缓存命中、网格与参数失效、损坏重算及失败后可重试。
- `StarAssetPipelinePublicHeadersCheck` 通过。
- 启用 Physics 和 CoACD 的完整构建及 21 项 CTest 全部通过。

## 阶段边界

本阶段交付资产管线接口与凸包数据。可视化导入面板、自动修补开放网格以及将分解结果绑定到 Jolt 复合体属于后续工作。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
