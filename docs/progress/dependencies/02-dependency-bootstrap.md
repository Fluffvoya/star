# 跨平台依赖阶段 2 首次安装与工具锁

[入口说明](../../architecture/dependency-bootstrap.md)。使用锁定仓库和工具版本的现有 vcpkg 首次安装 18 项到独立安装树，再用另一全新 Shipping 目录和预热缓存执行 win-shipping、game、STAR_MINGW=ON、STAR_OFFLINE=ON。Slang Windows 归档 SHA256 与官方记录一致。配置生成 26 条链接记录，静态 mimalloc 启用。构建完成，CTest 22/22，含两个 D3D11 示例、Vulkan 和 D3D11 像素测试。错误主机与 Shipping full 组合被拒绝。

本次使用缓存和 --no-downloads，未拔网，也未从零下载私有 vcpkg。libclang、平台 SDK 仍由宿主提供。自定义开发 triplet 的结果随下一阶段记录。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
