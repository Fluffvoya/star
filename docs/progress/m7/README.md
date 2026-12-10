# M7 D3D12 与 Metal 后端

验收依据为[实现方案 §20](../../architecture/implementation-plan.md#m7-d3d12-与-metal-后端可从-m4-后期开始)及
[图形后端](../../adr/0003-graphics-backends.md)、[着色器语言](../../adr/0004-shader-language.md)两项决策。

| 阶段 | 交付 | 状态 |
| --- | --- | --- |
| 01 | [Slang 多目标构建](01-slang-targets.md) | Windows 验证 DXIL、MSL 和 SPIR-V 产物，并运行 Vulkan 三角形 |
| 02 | [Windows D3D12 设备初始化](02-d3d12-device.md) | Windows 实机通过 Agility 加载和 GPU 复制回读 |
| 03 | [Windows D3D12 RHI 三角形呈现](03-d3d12-presentation.md) | Windows 实机通过 D3D12 与 Vulkan 呈现 |
| 04 | [macOS Metal RHI 三角形呈现与缓冲区](04-metal-presentation.md) | 代码已接入，macOS 构建与实机验收暂缓 |
| 05 | [D3D12 Modern bindless 缓冲区与 GPU 剔除](05-d3d12-gpu-culling.md) | Windows 实机通过 GPU 剔除、间接绘制和参数回读 |
| 06 | [Vulkan Modern bindless 缓冲区与 GPU 剔除](06-vulkan-gpu-culling.md) | Windows 和 Linux Vulkan 实机通过 |
| 07 | [Metal Modern argument buffers 与 GPU 剔除](07-metal-gpu-culling.md) | 代码已接入，macOS 构建与实机验收暂缓 |
| 08 | [Windows 示例功能对照与收尾](08-windows-acceptance.md) | Windows 通过，Linux Vulkan 结果见阶段 06，macOS 实机验收暂缓 |

M5 已将图形管线、采样器、绑定组、纹理视图和交换链接入 RHI。
前向渲染仍使用 Vulkan 专用实现。将前向示例迁移到统一 RHI 时，需要补齐该路径所需的计算、资源状态和同步能力。
[M5 阶段 01](../m5/01-rhi-presentation.md)
