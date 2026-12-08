# M7 阶段 03 Windows D3D12 RHI 三角形呈现

- 日期为 2026-12-08，分支为 `feat/m7-d3d12-presentation`。
- `createD3D12Device` 接入统一 `Device`。三角形样例由 `--d3d12` 启用，使用与 Vulkan 相同的 RHI 绘制入口。

## 交付

- 使用 Slang DXIL 创建无资源绑定的图形管线。交换链使用 DXGI flip discard 和 RTV 描述符堆，命令列表在呈现和颜色附件之间切换布局，有 Enhanced Barriers 时使用增强屏障。
- 图形队列提交后等待 GPU 栅栏。销毁或者调整交换链前先等待队列，新建交换链图像使用新代数的 RHI 句柄。
- GPU 设备移除时，DRED 日志记录命令列表的面包屑进度和页故障地址。新读取路径待设备移除场景复验。
- `STAR_TEST_D3D12=ON` 启用两项本地 GPU 测试，分别覆盖设备复制回读和窗口呈现。两项均要求实际 D3D12 设备。

## Windows x64 验证

使用 Development、MinGW-w64 GCC 16.2、Agility SDK 619、Slang 2026.18.2 和 NVIDIA GeForce RTX 5060 Laptop GPU。

| 检查 | 结果 |
| --- | --- |
| `d3d12-device` | GPU 缓冲区复制并回读，内容比对通过 |
| `d3d12-present-triangle` | 用构建生成的 DXIL 创建管线，在 D3D12 上呈现 12 帧 |
| `star-present-triangle --frames=12 --validation` | 在 Vulkan 上呈现 12 帧，启用 Khronos 验证层及同步验证 |
| 完整 Development 构建与 CTest | 25/25 通过，含 RHI 公共头检查 |

```powershell
cmake -S . -B build/m6-win-dev -DSTAR_BUILD_D3D12=ON -DSTAR_TEST_D3D12=ON
cmake --build build/m6-win-dev --target StarPresentTriangle StarD3D12DeviceSmoke StarRHITests StarRHIPublicHeadersCheck
ctest --test-dir build/m6-win-dev -R '^(d3d12-.*|rhi-tests)$' --output-on-failure
```

本阶段图形管线支持单颜色附件和无顶点缓冲区绘制。RHI 的通用资源、绑定组和 Modern 路径待接入。D3D12 调试层与 GPU 验证仍受本机 Graphics Tools 缺失限制。Linux 与 macOS 实机验收按维护者要求暂缓。
