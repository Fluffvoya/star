# M6 阶段 16 输入动作修饰器

- 日期：2026-12-04
- 实现分支：`feat/m6-input-modifiers`
- 验证环境：Windows x64 MinGW-w64 16.2，Development

## 交付

- 轴动作支持按秒配置指数平滑，按下与释放仍对应原始输入变化。禁用动作映射会立即清除平滑后的输出。
- 按钮动作可选择长按或多击。连续按住达到阈值触发长按。在相邻按下间隔满足窗口配置时，达到指定次数触发多击。同一帧内完成多击时可同时报告按下和释放。
- 版本 1 的 `InputActions` 增加可选 `Modifiers`，支持 `SmoothingSeconds`、`HoldSeconds`、`TapCount` 和 `TapWindowSeconds`。已有资产沿用原行为。
- 两个交互示例向输入更新提交实际帧时长。直接使用 C++ API 的调用方可以通过带帧时长的 `PlayerInput::update` 推进计时。

## 验证

- 完整构建通过。`input-tests` 覆盖长按边界、多击超时、焦点丢失、轴平滑、禁用映射及 YAML 参数校验。两个示例的脚本验证通过。
- 并行 CTest 通过 20 项。`jobs-worker-count` 打印通过后退出超时，与[阶段 06](06-character-joints.md)记录的 Windows 问题一致。单项复跑通过。

## 阶段边界

Linux x64、macOS arm64、Windows MSVC 和实体手柄未在本阶段验证。
