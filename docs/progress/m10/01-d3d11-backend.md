# M10 阶段 1 原生 RHI 与 DXBC

2026-12-16，分支 `feat/m10-d3d11-backend`。Windows x64，MinGW、CMake 和 Ninja。

## 交付

按[图形后端决策](../../adr/0003-graphics-backends.md)实现硬件 FL 11_0、Device5、Context4、DXGI 翻转交换链。
各列表独立录制，提交线程在立即上下文回放，使用事件查询等待 GPU。资源使用代数句柄，
提交后由 D3D11 持有在途对象。结束 pass 时解除绑定，避免视口颜色目标与采样冲突。

Slang 离线编译 SM 5.0 DXBC。按阶段和布局顺序匹配 FXC 反射寄存器，推送常量保留 b0。
Basic 只提供图形队列，关闭 bindless、间接绘制及独立计算，不接受存储绑定。
当前面向单顶点流、二维单层单 mip 纹理、一个颜色目标和可选深度目标。

## 验证

Development 构建 StarSpriteVulkanSmoke 后运行 CTest 的 sprite-d3d11 和 sprite-vulkan，2/2 通过。
同一组 8×8 像素断言检查纹理切换、索引绘制、透明混合和清屏。D3D11 Basic 使用 Intel UHD Graphics，
Vulkan 使用 NVIDIA GeForce RTX 5060 Laptop GPU。另检查无效字节码、过期句柄和计算队列拒绝。
窗口呈现、应用选择和 Shipping 包留给后续阶段。未验证 MSVC、Linux 或 macOS。
