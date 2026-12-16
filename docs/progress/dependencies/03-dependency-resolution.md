# 跨平台依赖阶段 3 依赖选择与发布检查

集中 SDL3、压缩、哈希、物理、动画、UI 和导入包查找。Unix 开发入口在独立工程探测系统 Config 包，功能组不全时回退。检测到同一 port 再次作为传递依赖安装时，重新使用完整 vcpkg 图。此回退粒度偏保守。Windows 模拟探测中 7 个候选通过编译，Vulkan 组缺 VMA，整组未选。未验证 Unix 真机系统包和冲突恢复。

Shipping 22/22，Development minimal 15/15，含独立游戏模块。另运行 tests/dependency_audit.cmake 正反例通过。修复无编辑器场景的测试依赖、D3D12 SDK 导入库判定及分配器配置映射。审计曾拦下 Debug mimalloc，修正后 Shipping 链接行无 debug/lib，Box2D 和 LZ4 也采用 Release。开发目录已自动部署 SDL3、xxHash、LZ4、Zstd DLL。禁用发布策略的负例被拒绝。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
