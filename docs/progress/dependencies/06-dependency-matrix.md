# 跨平台依赖阶段 6 本地矩阵与参考版本

[入口及平台先决条件](../../architecture/dependency-bootstrap.md) · [阶段索引与剩余验收](README.md)

12 组预设名称和映射检查通过。增加系统包组筛选、排除旧目录、卸载记录、版本漂移测试。仅为实际运行的 Windows MinGW Shipping game 保存参考版本，其他平台待验证。修复首次配置找不到 MinGW D3D12 导入库的问题，按工具缓存和构建目录分开加锁。完整开发配置使用本机 LLVM 头文件和 libclang。

| 本机配置 | 结果 |
| --- | --- |
| Debug minimal | 19/19 |
| Development minimal | 19/19 |
| Development full | 38/38，包含独立游戏、生成反射、导入、编辑器和 UI。初次两个复制到临时目录的启动器找不到 DLL，限定动态配置中两个测试的子进程 PATH 后 2/2 复验及全量通过 |
| Profile，无编辑器、启用游戏 UI、关闭 Vulkan | 19/19 |
| Shipping game | 26/26，预热后 STAR_OFFLINE=ON、参考版本比对和打包通过，两包 SHA256、逐文件校验、显式选择和回退通过 |
| Shipping basic | 25 项通过，未构建 Vulkan，像素测试 1 项跳过 |

编辑器 D3D11 Basic、Intel UHD、120 帧，已截图，末帧 10 次 ImGui 绘制。两包默认呈现使用 Vulkan Modern、RTX 5060 Laptop，显式 D3D11 及自动回退均使用 Intel UHD。没有将回退计作 D3D12 通过。

本机没有可用 MSVC、WSL 发行版和 Apple Silicon。实测使用已有锁定 vcpkg 与预热工具缓存，未做从空缓存下载所有工具、物理断网、干净机器或完整签名发布验收。官方平台的硬件验收仍开放。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
