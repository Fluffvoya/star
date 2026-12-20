# 开发、架构与验证规则

适用于引擎实现、构建配置和测试任务。

- 实现方案与 ADR 是架构基线，按任务查阅 `docs/architecture/implementation-plan.md` 与 `docs/adr/` 中的相关条目。缺少所需决策时向维护者确认，不自行推断。不要把 `[建议]` 升为已确认决策，也不要自行实现 `[待定]`。变更 `[决定]` 前先由维护者确认，再同步更新方案和 ADR。
- 引擎、工具和游戏使用 C++23（如适用）及 CMake + Ninja；不添加 MSBuild 或 Xcode 构建链路。Windows x64 与 macOS arm64 是编辑器和发布游戏的完整支持目标。Windows 仅保证 MSVC（19.40+），Clang/clang-cl、GCC/MinGW 不保证构建；反射仍要求 libclang 18+ 和匹配的 Clang 驱动。macOS 暂仅维护代码兼容性，无实机验收；Intel Mac 尽力支持。后续版本取消 Linux 支持，暂缓 Vulkan，仅维护 Windows 的 D3D12、D3D11 和 macOS 的原生 Metal。D3D11 是 Windows 1.0 的必验兼容后端。
- 项目由一人维护，使用本地验证，不引入 CI。运行仓库实际存在的检查和相关测试；报告测试结果以及未验证的平台。方案中列出的预设在脚手架建成前不是可用命令。
- 只改任务相关内容，保留用户现有改动。AI 生成的改动同样验证接口、线程与生命周期、跨平台行为和失败路径。
