# M8 阶段 08 场景动画组件与渲染接入

- 日期 2026-12-08
- 实现分支 `feat/m8-scene-animation`

`Animator` 和 `SkeletalMeshRenderer` 通过场景反射注册。动画图资产接受 YAML 及二进制归档，引用骨骼片段并声明参数、转换、循环、时间轴事件与根运动关节。AssetManager 负责读取资产，World 在 Animation 阶段并行采样，随后在主线程的系统阶段提供姿态、当前帧事件和根平移增量。根平移启用时从渲染姿态中移除，供角色控制逻辑单独消费。停止 Play 时清理播放状态。

场景渲染快照加载蒙皮网格，在 CPU 上计算变形顶点，再沿用场景的材质纹理、包围范围、层掩码和阴影提取。可以给动画组件启用 `preview`，让非 Play 状态下的 World 更新动画。公开的场景组件头仅依赖原有 SDK 模块和标准库。

Windows x64 MinGW 完整 Development 构建和 CTest 通过 32/32，包括独立游戏模块、场景动画及渲染快照、资产导入、UI 和现有 D3D12/Vulkan 验收。Signal Run 以 Vulkan 验证层及同步验证复跑 360 帧，中文界面收集全部四个信标。Linux x64 和 macOS arm64 尚未验证。
