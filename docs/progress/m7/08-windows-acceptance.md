# M7 阶段 08 Windows 示例功能对照与收尾

- 日期为 2026-12-08，分支为 `fix/m7-windows-backend-selection`。
- 三角形样例在 Windows 默认先尝试 D3D12，设备或所需 Modern 能力不可用时尝试 Vulkan。`--d3d12`、`--vulkan` 和 `--metal` 明确指定后端，各后端验收命令使用对应选项。
- Windows x64 MinGW-w64 GCC 16.2 的完整 Development 构建与 CTest 通过 29/29，包括前向场景、精灵、M6 示例脚本和本次 D3D12/Vulkan 验收。

## 同一功能检查

| 后端 | 着色器 | 普通三角形 | Modern 剔除与呈现 |
| --- | --- | --- | --- |
| Windows D3D12 | DXIL SM 6.6，Agility SDK 619 | 12 帧 | 29 条可见、38 条剔除，核对 67 条 GPU 间接命令后呈现 12 帧 |
| Windows Vulkan | SPIR-V 1.6，Vulkan 1.3 | 通过 | 同一 67 条参数全部匹配，呈现 12 帧，Khronos 验证层及同步验证无报错 |
| Linux x64 Vulkan | SPIR-V 1.6 构建规则 | 暂缓 | 暂缓 |
| macOS arm64 Metal | MSL 代码及反射产物已生成 | 暂缓 | 暂缓 |

Windows 两个后端使用 NVIDIA GeForce RTX 5060 Laptop GPU。独立配置 `STAR_BUILD_D3D12=OFF` 后，默认启动回退 Vulkan，并通过上述 Modern 检查。显式启动 `--d3d12` 返回 77，表示该构建的 D3D12 后端不可用。

```powershell
cmake -S . -B build/m6-win-dev -DSTAR_BUILD_D3D12=ON -DSTAR_TEST_D3D12=ON -DSTAR_TEST_VULKAN=ON
cmake --build build/m6-win-dev
ctest --test-dir build/m6-win-dev --output-on-failure
& build/m6-win-dev/bin/star-present-triangle.exe --d3d12 --modern --frames=12
& build/m6-win-dev/bin/star-present-triangle.exe --vulkan --modern --frames=12 --validation
```

## 剩余边界

- [实现方案 §20](../../architecture/implementation-plan.md#m7-d3d12-与-metal-后端可从-m4-后期开始) 的三平台验收尚未关闭。按维护者要求暂缓 Linux 和 macOS 原生验收。macOS 的 GPU 回读、管线档案和呈现尚无运行证据。
- Modern 已覆盖三角形样例的缓冲区绑定、GPU 剔除和非索引间接绘制。材质的 bindless 纹理与采样器和前向场景的 GPU 驱动绘制仍待接入。编辑器、前向渲染和 M6 窗口示例继续使用各自已有的 Vulkan 路径。
- Metal 管线档案当前是设备内缓存。D3D12 调试层及 GPU-based validation 在当前 Windows 主机缺少 Graphics Tools 时无法启用。
