# ADR-0022：后续版本的平台与图形后端

- 状态：已确认
- 日期：2026-12-20
- 关联：[实施基线](../architecture/implementation-plan.md)、[后续路线](../architecture/design-reference.md#roadmap)

## 背景与备选方案

保留 Linux 实验性构建和 Windows Vulkan 回退需要持续维护额外的依赖、着色器目标、打包流程和验收组合。只取消 Linux 仍需单独验证 Windows Vulkan。删除全部旧实现则会增加日后重新评估 Vulkan 的成本。

## 决定

后续版本取消 Linux 支持，暂缓所有平台的 Vulkan 开发。替代 [ADR-0021](0021-platform-support.md) 中的 Linux 范围和 [ADR-0003](0003-graphics-backends.md) 中的后端清单、选择顺序及验收矩阵。其余工具链、能力分层和 RHI 边界继续有效。

- Windows x64 默认使用 D3D12，失败后直接回退到 D3D11。显式选择只尝试指定后端。
- macOS 使用原生 Metal。arm64 暂仅维护代码兼容性，实机验收待补。Intel Mac 仍为尽力支持。
- Null 仅供无图形输出的场景使用。保留旧源码，后续构建、测试、发布和新功能均不依赖 Linux 或 Vulkan。

## 后果

从维护范围移除 Linux 预设、平台适配、SDK 和游戏打包，以及 Vulkan 依赖、专用着色器目标、运行时选择与回退、专项测试。旧的 [ADR-0019](0019-renderer-vulkan-boundary.md) 提议不再推进。保留的 Vulkan 实现不得成为其余后端的构建前提。

1.0 源码与旧发行包仍可能包含这些路径。迁移和验收按设计参考 §20.1 执行。
