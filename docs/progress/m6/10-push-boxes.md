# M6 阶段 10 3D 角色推箱和音效示例

- 日期：2026-12-03
- 实现分支：`feat/m6-push-boxes`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，NVIDIA GeForce RTX 5060 Laptop GPU，Vulkan，本机默认音频输出设备

## 交付

- 在启用 `STAR_BUILD_PHYSICS` 且有 Vulkan 着色器工具链时构建 `star-push-boxes`。WASD 或手柄左摇杆移动，空格或手柄南键跳跃，R 重置。将橙色箱子推到绿色目标区。
- 角色由 Jolt 胶囊控制，箱子为动态刚体。推箱触发挂在箱子位置的空间音效，默认设备不可用时继续用离线混音。
- 示例使用 RHI 深度通道呈现关卡，提供无窗口脚本验证和自动推箱展示模式。

## 验证

- `push-boxes-verify` 通过键盘动作驱动角色与箱子，箱子到达目标区，触发四次空间音效，离线 PCM 峰值为 `0.0625677`。
- `star-push-boxes --demo --frames=240 --validation` 在 RTX 5060 Laptop Vulkan 适配器呈现 240 帧，启用同步验证。默认设备成功启动，触发四次音效，最终箱子 X 坐标为 `4.63762`。

## 阶段边界

示例直接使用 Audio、Input 和 Physics，场景组件、编辑器序列化以及正式平台的联合验收待后续阶段。Linux x64、macOS arm64、Windows MSVC 和物理手柄尚未验证。
