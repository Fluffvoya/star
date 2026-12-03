# M6 阶段 09 瓦片平台跳跃示例

- 日期：2026-12-03
- 实现分支：`feat/m6-platformer`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，NVIDIA GeForce RTX 5060 Laptop GPU，Vulkan

## 交付

- 在启用 `STAR_BUILD_PHYSICS` 且可构建精灵着色器时生成 `star-platformer`。示例结合输入映射、图集与瓦片区块、Box2D 碰撞和跳跃，目标是到达右侧高台。
- 游戏用 A/D、方向键或手柄左摇杆移动，用空格或手柄南键跳跃。R 重置角色，Tab 在编辑和试玩之间切换。
- 编辑模式中按 1–3 选择瓦片，左键绘制，右键擦除，F5 存为 `platformer-edited.map`。用 `--level=platformer-edited.map` 重新打开。横向连续的实体瓦片共用碰撞盒，返回试玩时重建关卡物理。

## 验证

- `platformer-verify` 使用键盘动作映射与固定步进，从出生点越过五级平台并到达终点，同时验证地图保存、覆盖和重读。
- `star-platformer --frames=30 --validation` 在 NVIDIA Vulkan 适配器上完成 30 帧窗口呈现，启用了同步验证。

## 阶段边界

瓦片编辑器位于示例应用中。Star Editor 的瓦片面板、轮廓链碰撞体以及瓦片动画仍待接入。本阶段未实测物理手柄、Linux x64、macOS arm64 或 Windows MSVC。
