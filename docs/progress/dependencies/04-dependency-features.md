# 跨平台依赖阶段 4 功能裁剪和独立 SDK

[使用说明](../../architecture/dependency-bootstrap.md)。基础清单缩减至 SDL3、xxHash、Zstd 和 LZ4。分离 allocator、sample-math、vulkan，移除未使用的 doctest。Windows basic 新树的 status 未安装 volk、VMA、Vulkan-Headers、D3D12MA 或 Agility。22 项通过，sprite-vulkan 按预期跳过，D3D11 两款游戏及像素测试通过。多后端 game 23/23，minimal 开发 16/16。

动态 SDK 生成构建树和安装树 Config。独立游戏夹具切换为 find_package，安装树编译链接 5 个模块，导出文件无 EnTT、vcpkg 和 third-party 引用。故意用 Debug 消费 Development SDK 配置失败。运行时 DLL 由开发宿主提供。关闭编辑器启用 UI 的独立构建留到最终矩阵复验。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
