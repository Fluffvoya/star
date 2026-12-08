# M7 阶段 02 Windows D3D12 设备初始化

- 日期为 2026-12-08，分支为 `feat/m7-d3d12-device`。
- RHI 内部新增 D3D12 设备初始化，按 DXGI 高性能优先顺序选择硬件适配器。通过独立设备工厂加载 Agility SDK，查询 Shader Model 和 Enhanced Barriers，并初始化 D3D12MA。
- 设备工厂启用 DRED 自动面包屑和页故障记录。Windows 安装 Graphics Tools 后可通过 `--validation` 或 `--gpu-validation` 请求调试层。[Microsoft Agility SDK 规范](https://microsoft.github.io/DirectX-Specs/d3d/D3D12Redistributable.html)

## 构建与依赖

在启用测试的 Windows 构建上设置 `STAR_BUILD_D3D12=ON`。vcpkg 清单固定 DirectX-Headers 1.619.5（MIT）、DirectX 12 Agility SDK 1.619.5（Microsoft 可再分发许可）和 GPUOpen D3D12MA 3.2.0（MIT）。构建会将 Agility DLL 复制到测试程序相邻的 `D3D12` 目录。

```powershell
cmake -S . -B build/m6-win-dev -DSTAR_BUILD_D3D12=ON
cmake --build build/m6-win-dev --target StarD3D12DeviceSmoke StarRHITests
& build/m6-win-dev/bin/star-d3d12-device-smoke.exe
ctest --test-dir build/m6-win-dev -R rhi-tests --output-on-failure
```

本地复验使用已有的 M6 Development MinGW 构建，其 vcpkg 自动安装已关闭。单独安装 D3D12 依赖后，将对应的 `x64-mingw-dynamic` 前缀加入 `CMAKE_PREFIX_PATH`。

## 验证结果

| 检查 | 结果 |
| --- | --- |
| Windows x64 Development 构建 | 通过，编译器 MinGW-w64 GCC 16.2 |
| 设备创建 | 实际使用 NVIDIA GeForce RTX 5060 Laptop GPU，设备报告 SDK 619 与 SM 6.6 |
| GPU 复制回读 | D3D12MA 分配上传、GPU 和回读缓冲区，经 Enhanced Barriers 切换 GPU 缓冲区访问，栅栏完成后逐字节比对通过 |
| `rhi-tests` | 1/1 通过 |
| `--gpu-validation` | 当前系统返回 `DXGI_ERROR_SDK_COMPONENT_MISSING`，调试层及 GPU 验证待复验 |

DRED 本阶段验证配置接口及设备创建。设备移除后的诊断读取、统一 RHI 的设备入口、资源绑定和交换链属于后续阶段。
