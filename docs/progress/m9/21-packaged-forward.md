# Shipping 静态前向渲染

Windows 与 Linux 的 Cook 工具在存在内置材质变体时将四个预编译 SPIR-V 模块登记到资产表和 Pak。启动器通过同一挂载栈读取着色器和变体清单。在第一次显示网格前预热 Vulkan 管线。预热后更新相机和灯光，几何体采用首帧静态快照。当前通过离屏图像回读到窗口表面，仍有回读成本，不支持动态几何体更新。

本机将 OBJ 三角形场景经 star package 生成 Windows ZIP，解压到独立目录，PATH 仅保留系统目录。包内无松散 SPIR-V，四个模块共 25052 字节。使用 --verify-render 在 RTX 5060 Laptop GPU 完成预热、绘制及窗口呈现后退出。

Development 下的场景、编辑器、Cook 和 Vulkan 测试 4/4 通过。Vulkan 测试使用基础包中的字节码和补丁包中的变体清单渲染并检查截图。Windows Shipping 启动、配置、补丁及异常转储回归通过。此处只覆盖 Vulkan 内置静态前向路径。
