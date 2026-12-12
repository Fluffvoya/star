# 双示例跨平台打包目标

单体 Shipping 构建新增 StarPlatformerPackage 和 StarPushBoxesPackage，复用平台打包脚本。STAR_SAMPLE_PACKAGE_DIR 指定输出目录，STAR_SAMPLE_RUNTIME_DIRS 和 STAR_SAMPLE_LICENSE_FILES 传递运行库目录和许可证。每次发布选择新的输出目录，打包脚本保留已有压缩包。

macOS 默认选择 STAR_PORTABLE_SAMPLES，移除示例对 Vulkan 着色器目标的硬依赖，应用包从 Contents/Resources/Game.pak 读取。Platformer 用 SDL 绘制原有图集、瓦片网格与动画，Push Boxes 以正交投影和面排序呈现物理场景。该路径未使用 Vulkan 版的深度缓冲，遮挡效果可能不同。

按约定仅在 Windows 本机验证。分别用可移植和 Vulkan 配置构建两个示例，四个独立 ZIP 都在精简 PATH 下通过玩法和 12 帧窗口检查。可移植路径使用 SDL 的 Direct3D 11 驱动，Vulkan 使用 RTX 5060 Laptop GPU。两次推箱子脚本均到达 x=4.03846 并播放四个空间音效。Linux 和 macOS 实机验收仍待执行。
