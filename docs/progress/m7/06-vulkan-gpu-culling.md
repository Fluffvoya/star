# M7 阶段 06 Vulkan Modern bindless 缓冲区与 GPU 剔除

- 日期为 2026-12-08，分支为 `feat/m7-vulkan-gpu-culling`。
- Vulkan RHI 接入计算管线、存储缓冲区描述符索引和间接绘制。Slang SPIR-V 使用 set 0、binding 2 的存储缓冲区运行时数组。描述符容量受设备报告的 update-after-bind 限制，最高 4096 个。
- GPU 计算结束后，显式的 Vulkan synchronization2 缓冲区屏障将存储写入同步到间接绘制与后续回读。硬件支持时使用多重间接绘制，否则逐条提交间接参数。
- Vulkan 与 D3D12 共用三角形样例的剔除流程、输入数据与参数核对，Vulkan 命令记录期间保留管线布局。

## Windows x64 验证

| 检查 | 结果 |
| --- | --- |
| `star-present-triangle --modern --frames=12 --validation` | 在 RTX 5060 Laptop GPU 上验证 29/67 条间接命令可见，呈现 12 帧，Khronos 验证层及同步验证无报错 |
| D3D12 Modern 三角形复验 | 同样验证 29/67 条间接命令可见，呈现 12 帧 |
| 相关 CTest 与 RHI 公共头 | 6/6 通过，含 Vulkan、D3D12 直接与间接三角形 |
| SPIR-V 剔除着色器 | 通过 Vulkan 1.3 验证并进入原生计算管线 |

```powershell
cmake -S . -B build/m6-win-dev -DSTAR_TEST_VULKAN=ON
cmake --build build/m6-win-dev --target StarPresentTriangle StarRHITests StarRHIPublicHeadersCheck
ctest --test-dir build/m6-win-dev -R '^(d3d12-.*|rhi-tests|vulkan-(present|modern)-triangle)$' --output-on-failure
```

## Linux x64 验证

在 Arch Linux x64、GCC 16.2.1、Development、NVIDIA GeForce RTX 5060 Laptop GPU（620.73.04）上，
Wayland 和 X11 各呈现 3 帧普通三角形和 12 帧 Modern 三角形。Modern 测试在两种窗口系统上均回读确认
67 条间接命令中有 29 条可见。两项呈现测试均启用 Khronos 验证层和同步验证，运行输出无验证错误。

完整配置与回归结果见 [Linux Vulkan 与 Cook 验收](../m9/06-linux-acceptance.md)。当前 bindless 表覆盖存储缓冲区，
前向渲染器的材质绑定和场景剔除仍待接入。
