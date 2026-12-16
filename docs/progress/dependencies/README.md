# 跨平台依赖治理

[当前构建入口](../../architecture/dependency-bootstrap.md) · [设计目标](../../architecture/cross-platform-dependencies.md)

| 阶段 | 结果 |
| --- | --- |
| [1 盘点](01-dependency-audit.md) | 识别旧安装树混用，建立审计目录 |
| [2 首次安装](02-dependency-bootstrap.md) | 固定 vcpkg 和 Slang，分开宿主工具和目标依赖 |
| [3 解析](03-dependency-resolution.md) | 统一主要依赖来源，检查导入目标和实际链接行 |
| [4 裁剪](04-dependency-features.md) | 独立功能组合，导出动态 SDK |
| [5 打包](05-package-notices.md) | 归档依赖声明和文件摘要，复验 Windows 两个示例 |
| [6 本地矩阵](06-dependency-matrix.md) | Windows MinGW 实测，其他环境分项记录 |

## 还需完成的发布验收

- Windows MSVC x64 重新构建四种配置，验证 VC 运行库部署、D3D12、Vulkan、D3D11 和自动回退。MinGW 的结果不能代替 MSVC。
- Linux x64 锁定通过实测的本地容器镜像和编译器，检查实际 GLIBC、GLIBCXX、CXXABI 需求，在最低支持版本和 X11、Wayland 两种会话分别验证 Vulkan。
- macOS 13+ Apple Silicon 验证所有依赖的部署目标、Metal、应用加载路径、签名和公证。Intel Mac 另测。
- 在 Linux 和 macOS 开发机分别测试系统包成功、版本过旧、缺包及传递冲突。首次空缓存下载和已预热后的物理断网复验分别记录。
- 逐平台复查编译器运行库及资产再分发要求，在没有 SDK 的干净机器验证两个游戏包后再认定为正式发布候选。
