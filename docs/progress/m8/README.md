# M8 动画与游戏 UI

验收依据为[实现方案 §20](../../architecture/implementation-plan.md#m8-动画与游戏-ui)、[动画 §14.3](../../architecture/implementation-plan.md#143-动画)及[游戏 UI ADR](../../adr/0013-game-ui.md)。

| 阶段 | 交付 | 状态 |
| --- | --- | --- |
| 01 | [精灵动画资产与播放](01-sprite-animation.md) | Windows x64 MinGW 通过模块测试及 Vulkan 样例启动 |
| 02 | [骨骼归档与 Ozz 采样](02-skeletal-runtime.md) | Windows x64 MinGW 通过烘焙、采样与混合测试 |
| 03 | [动画图、事件、根位移与双骨 IK](03-animation-graph.md) | Windows x64 MinGW 通过动画行为及平台样例测试 |
| 04 | [游戏 UI 元素树、布局与输入](04-ui-layout.md) | Windows x64 MinGW 通过布局、样式和输入测试 |
| 05 | [游戏 UI 文字与本地化](05-ui-text.md) | Windows x64 MinGW 通过文字排版、CJK 回退及本地化测试 |
| 06 | [Signal Run 示例与 Vulkan 验收](06-showcase.md) | Windows x64 MinGW 通过示例脚本及 Vulkan 实机呈现 |
| 07 | [glTF、FBX 蒙皮模型导入](07-skinned-import.md) | Windows x64 MinGW 通过两类动画文件的导入、烘焙及变形测试 |
| 08 | [场景动画组件与渲染接入](08-scene-animation.md) | Windows x64 MinGW 完整构建和 CTest 32/32 |
| 09 | [混合节点与 Windows 总验收](09-authored-blends-and-acceptance.md) | Windows x64 MinGW CTest 32/32，Vulkan 示例完成中文流程 |
| 10 | [Linux 物理、动画与游戏 UI 验收](10-linux-acceptance.md) | Linux x64 CTest 31/31，三个 Vulkan 示例实机通过 |
