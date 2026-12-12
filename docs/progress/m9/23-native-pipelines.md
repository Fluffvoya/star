# D3D12 和 Metal 场景管线

启用 STAR_COOK_D3D12 的工具生成并打包 DXIL，默认随 STAR_BUILD_D3D12 开启。macOS 目标生成 Metal 源码，交给现有 Metal 设备编译。启动器按材质清单和实际网格预建管线，支持遮罩、透明混合和剔除。Metal 扩展图形常量并沿用 BinaryArchive。Windows 自动收集启动器旁的 D3D12Core.dll，指定 --d3d12 可直接选用 D3D12，Vulkan 设备不可用时也可回退。

本机 Windows 端到端测试由 Cook 工具和启用 D3D12 的单体 Shipping 启动器组成。独立 ZIP 解压后仅保留系统 PATH，使用 RTX 5060 Laptop GPU 预热并呈现。新增回归检查生成含常规网格和遮罩材质的包，核实绘制前生成两个原生管线。开发版场景、编辑器、Cook 和 Vulkan 补丁测试 4/4 通过。

Windows 上完成 Metal 着色器生成和 macOS 目标 Cook，未在 macOS 编译或运行。此原生路径支持基础色和逐顶点方向光，按三角形排序，交叉面可能出现遮挡误差。尚未提供 Vulkan 前向路径的完整纹理、阴影和深度附件功能。
