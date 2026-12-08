# M7 阶段 05 D3D12 Modern bindless 缓冲区与 GPU 剔除

- 日期为 2026-12-08，分支为 `feat/m7-d3d12-gpu-culling`。
- D3D12 RHI 增加计算管线、根常量、显式缓冲区访问转换和间接绘制。资源绑定 Tier 3 设备可使用一个包含 100 万个槽位的 shader-visible CBV/SRV/UAV 堆。当前为存储缓冲区创建原始 SRV 与 UAV，索引随缓冲区生命周期有效。[Microsoft SM 6.6 动态资源规范](https://microsoft.github.io/DirectX-Specs/d3d/HLSL_SM_6_6_DynamicResources.html)
- 三角形样例的 `--modern` 路径每帧在 GPU 上剔除 67 个裁剪空间包围球。Compute shader 通过描述符索引读取边界并写入间接绘制参数。D3D12 从 GPU 生成的缓冲区执行绘制，再回读所有参数与样例的预期值比对。
- 同一个 Slang 剔除 shader 可以生成 DXIL、SPIR-V 和 MSL。Vulkan 和 Metal 的 Modern 运行入口留给各后端阶段。

## Windows x64 验证

使用 Development、MinGW-w64 GCC 16.2、Agility SDK 619、Slang 2026.18.2 和 NVIDIA GeForce RTX 5060 Laptop GPU。

| 检查 | 结果 |
| --- | --- |
| `d3d12-gpu-culling` | 29 个可见、38 个剔除，67 条 GPU 绘制参数全部匹配，呈现 12 帧 |
| D3D12 复制回读、直接三角形与 `rhi-tests` | 通过，本次相关 CTest 共 4/4 |
| Vulkan 直接三角形 | 开启验证层与同步验证，呈现 12 帧 |
| 剔除 shader | 三后端产物生成通过，SPIR-V 同时通过 `spirv-val` |

```powershell
cmake --build build/m6-win-dev --target StarPresentTriangle StarPresentTriangleCullShaders StarD3D12DeviceSmoke StarRHITests
ctest --test-dir build/m6-win-dev -R '^(d3d12-.*|rhi-tests)$' --output-on-failure
```

当前剔除路径使用样例中的裁剪空间包围球和非索引绘制。前向渲染器的场景剔除与索引间接批次、材质的 bindless 纹理和采样器仍待接入。D3D12 GPU 验证层继续受本机 Graphics Tools 缺失限制。
