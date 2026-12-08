# M8 阶段 01 精灵动画资产与播放

- 日期 2026-12-08
- 实现分支 `feat/m8-animation-core`

Animation 模块支持 `SpriteAnimation` 的 YAML 和二进制归档，以及按图集 GUID 和区域名指定帧。每帧使用毫秒时长，可带进入事件。播放器按进入顺序返回事件，支持循环、单次播放并停留在最后一帧，以及重播。事件过多时返回错误并保留播放位置。

Platformer 从资产加载步行动画，角色在地面移动时播放。示例预先上传帧几何，沿用现有 Vulkan 精灵渲染路径。

Windows x64 MinGW Development 构建通过 `StarAnimationPublicHeadersCheck`。`animation-tests` 和 `platformer-verify` 均通过，覆盖归档往返、循环边界、事件、无效输入、播放结束和样例脚步事件。RTX 5060 Laptop GPU 上，`star-platformer --frames=20` 呈现 20 帧。

骨骼动画、共享动画图和游戏 UI 由后续阶段交付。此阶段尚未验证 Linux x64 和 macOS arm64。
