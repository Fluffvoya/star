# M6 阶段 12 2D 物理与音频场景组件

- 日期：2026-12-04
- 实现分支：`feat/m6-scene-components`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Box2D 3.1.1

## 交付

- 场景注册 `RigidBody2D`、`BoxCollider2D`、`CircleCollider2D`、`AudioSource` 与 `AudioListener` 的反射元数据，可通过场景 YAML 保存和恢复。
- 启用 `STAR_BUILD_PHYSICS` 时，World 在物理阶段为每个 Scene 同步 Box2D 刚体，采用 World 的固定步长。组件与物体移除会在下一物理步清理刚体，停止试玩与卸载会销毁物理状态。
- 场景对象可通过句柄设置 2D 速度和施加冲量。运动体的 XY 位置与绕 Z 旋转写回 Transform，保留 Transform 的 Z 位置。

## 验证

- `scene-tests` 验证物理与音频组件严格 YAML 往返，以及 120 Hz 场景步进、落地、冲量、移除碰撞体和退出试玩清理。
- `physics-tests` 与 `StarScenePublicHeadersCheck` 通过。

## 阶段边界

2D 同步支持根对象上的单个盒形或圆形碰撞体。音频组件的播放驱动、3D 场景组件、插值和场景级接触事件仍待接入。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
