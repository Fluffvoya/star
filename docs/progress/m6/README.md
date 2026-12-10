# M6 物理、音频、输入、2D

M6 的交付要求见[实现方案 §20](../../architecture/implementation-plan.md#m6-物理音频输入2d)。最终验收包括角色行走、推箱与音效的 3D 示例，以及带瓦片地图关卡的平台跳跃 2D 示例。

Windows x64 MinGW 已通过验收，见[收尾报告](24-m6-completion.md)。Linux x64 已通过物理、音频、输入和两个示例复验，见 [Linux 验收](../m8/10-linux-acceptance.md#m6-物理音频与-2d)。

| 阶段 | 报告 |
| --- | --- |
| 01 输入动作基础 | [Windows x64 MinGW 验证记录](01-input-actions.md) |
| 02 手柄与玩家设备分配 | [Windows x64 MinGW 验证记录](02-gamepad-input.md) |
| 03 音频设备与播放基础 | [Windows x64 MinGW 验证记录](03-audio-playback.md) |
| 04 Box2D 世界与刚体 | [Windows x64 MinGW 验证记录](04-box2d-world.md) |
| 05 Jolt 世界与刚体 | [Windows x64 MinGW 验证记录](05-jolt-world.md) |
| 06 3D 角色与关节 | [Windows x64 MinGW 验证记录](06-character-joints.md) |
| 07 精灵图集与瓦片网格 | [Windows x64 MinGW 验证记录](07-sprite-tilemap.md) |
| 08 RHI 精灵渲染 | [Windows x64 Vulkan 实机记录](08-sprite-renderer.md) |
| 09 瓦片平台跳跃示例 | [Windows x64 Vulkan 实机记录](09-platformer.md) |
| 10 3D 角色推箱和音效示例 | [Windows x64 Vulkan 与音频实机记录](10-push-boxes.md) |
| 11 输入动作资产与重绑配置 | [Windows x64 MinGW 验证记录](11-input-assets.md) |
| 12 2D 物理与音频场景组件 | [Windows x64 MinGW 验证记录](12-scene-components.md) |
| 13 CoACD 凸分解 | [Windows x64 MinGW 验证记录](13-coacd.md) |
| 14 3D 凸包与复合碰撞体 | [Windows x64 MinGW 验证记录](14-convex-colliders.md) |
| 15 场景音频播放 | [Windows x64 MinGW 验证记录](15-scene-audio.md) |
| 16 输入动作修饰器 | [Windows x64 MinGW 验证记录](16-input-modifiers.md) |
| 17 编辑器凸包烘焙 | [Windows x64 Vulkan 实机记录](17-editor-convex-bake.md) |
| 18 3D 物理场景组件 | [Windows x64 MinGW 验证记录](18-scene-physics-3d.md) |
| 19 瓦片地图编辑器 | [Windows x64 Vulkan 实机记录](19-editor-tilemaps.md) |
| 20 M6 总体验收 | [Windows x64 Vulkan 与音频实机验收](20-windows-acceptance.md) |
| 21 组件与生成器补齐 | [Windows x64 MinGW 验证记录](21-component-gap-closure.md) |
| 22 资产与 2D 缺口补齐 | [Windows x64 MinGW 验证记录](22-asset-and-2d-gaps.md) |
| 23 精灵图集资产与预览 | [Windows x64 MinGW 验证记录](23-sprite-atlas.md) |
| 24 M6 收尾 | [交付核对与 Windows x64 MinGW 复验](24-m6-completion.md) |
