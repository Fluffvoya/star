# ADR-0021：平台支持范围

> 后续版本的平台和图形后端范围以 [ADR-0022](0022-platform-and-graphics-scope.md) 为准。

- 状态：已确认
- 日期：2026-12-18
- 背景：单人维护，暂无 Mac 实机。替代 [ADR-0018](0018-implementation-baseline.md) 的平台验收要求。
- 备选：继续要求三平台实测，或仅维护 Windows。
- 决定：Windows x64 与 macOS arm64 是编辑器和发布游戏的完整支持目标。Windows 仅保证 MSVC（19.40+），Clang/clang-cl、GCC/MinGW 不保证构建；反射仍要求 libclang 18+ 和匹配的 Clang 驱动。macOS 暂仅维护代码兼容性，无实机验收；Intel Mac 尽力支持。Linux 不保证构建，不阻塞发布。
- 后果：按[发布矩阵](../architecture/implementation-plan.md)验收；保留可选预设和原有图形后端。
