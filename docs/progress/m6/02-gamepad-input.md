# M6 阶段 02 手柄与玩家设备分配

- 日期：2026-12-03
- 实现分支：`feat/m6-gamepad-input`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，共享引擎模块

## 交付

- 负责轮询应用队列的窗口可通过 `WindowDescriptor::gamepads` 启用 SDL3 手柄输入。窗口管理连接句柄并提供连接、断开、标准布局按键和归一化轴事件。
- 游戏可按连接事件的实例 ID 向各 `PlayerInput` 分配手柄，并单独关闭各玩家的键鼠输入。直接在连接事件所在帧分配手柄可接收初始状态。断开和取消分配会释放设备动作，窗口失焦时清空键鼠状态。
- 动作绑定支持手柄按钮和轴，提供每个绑定的死区、反转和缩放。轴值越过死区后重新映射至满量程，可与键盘组合绑定到同一动作。

## 验证

- `platform-tests` 使用 SDL 虚拟手柄覆盖连接、轴与按钮事件、断开和句柄释放。
- `input-tests` 覆盖两个玩家的设备隔离、死区、轴反转、取消分配和断开后的动作释放。
- `StarInputPublicHeadersCheck` 和 `StarPlatformPublicHeadersCheck` 通过独立编译。

## 阶段边界

物理手柄、Linux x64、macOS arm64 和 Windows MSVC 尚未验证。输入资产、持久化重绑、平滑与长按/多击仍待交付。
