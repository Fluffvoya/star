# M10 阶段 2 编辑器和 Shipping 双示例

2026-12-16，分支 `feat/m10-basic-apps`。Windows x64，MinGW、CMake 和 Ninja。

## 交付

编辑器、Platformer 和 Push Boxes 共用[窗口和后端选择](../../../engine/source/programs/common/window_renderer.hpp)。
Windows 自动按 D3D12、Vulkan、D3D11 尝试窗口、设备、可采样渲染目标和交换链。显式
`--d3d11`、`--vulkan`、`--d3d12` 仅尝试指定后端。SDL 便携版拒绝原生选择参数。

编辑器 UI、网格和模型预览离线生成 DXBC，修正裁剪空间 Y 方向。两个示例将 DXBC 和 SPIR-V 一起写入 Pak，
按能力选择。Platformer 走 CPU 生成精灵几何和图集批绘，Push Boxes 使用索引绘制、深度目标与逐物体常量。

## 结果

Windows Development 编辑器及单体 Shipping 两款游戏各运行三轮，每轮 12 帧，退出码均为 0。

| 模式 | 三个程序的实际后端 | 结果 |
| --- | --- | --- |
| 显式 D3D11 | D3D11 Basic，Intel UHD Graphics | 均通过 |
| 自动，进程指定不存在的 Vulkan 驱动清单 | D3D11 Basic，Intel UHD Graphics | 均通过 |
| 显式 Vulkan | Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU | 均通过 |

编辑器未编入 D3D12。Shipping 编入了 D3D12，实测因缺少采样渲染目标能力跳过。
两种 Basic 模式的 1600×900 编辑器截图 SHA-256 一致，末帧 10 个 ImGui 绘制调用。
与 Vulkan 截图比较，RGB 通道平均绝对差为 0.0302 以内（满量程 255）。

[应用回归](../../../tests/d3d11_application.cmake)还要求 Vulkan 不可用时显式选择 Vulkan 必须报错。
Development 选测 3/3，Shipping 选测 4/4（含两项玩法验证）。未验证 MSVC、Linux、macOS 或干净机器。
通用 StarGame 启动器和 Vulkan 专用 ForwardRenderer 不在本阶段应用范围内。
