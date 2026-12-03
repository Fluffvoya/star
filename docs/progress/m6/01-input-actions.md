# M6 阶段 01 输入动作基础

- 日期：2026-12-03
- 实现分支：`feat/m6-input-actions`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，共享引擎模块

## 交付

- 新增 `Star::Input`。`PlayerInput` 接收每帧的 `WindowEvent`，每个实例单独保存动作配置和按键状态。
- 支持键盘与鼠标按钮绑定、Button 的按下/抬起/持续状态，以及 Axis1D、Axis2D。多个数字输入可组成一个轴，二维合成结果限制在单位圆内。
- 动作映射按配置顺序消费控件。映射可在运行时启停、重绑，变更在下一次 `update()` 应用。失焦会释放已经按住的控件，自动重复按键不会重新触发动作。

## 验证

- 独立编译 `StarInputPublicHeadersCheck`。
- `input-tests` 与 `platform-tests` 均通过，覆盖一帧内完成的按下和抬起、失焦与重复事件、二维轴归一化、上下文消费和实例独立重绑。

## 阶段边界

当前调用方通过代码定义映射并负责将事件分发给相应玩家。输入资产与重绑持久化、手柄和设备分配、模拟输入修饰器及游戏示例属于后续阶段。Linux x64、macOS arm64 和 Windows MSVC 本阶段未验证。
