# M9 打包与发布

**主要功能完成，发布验收待关闭。**

两个 Shipping 示例已通过 Windows 开发机独立目录验证，仍需在未安装开发环境的 Windows 机器上验收。Linux 双示例已通过本机验收，当前包要求 GLIBC 2.43，需为最低环境重建。macOS 实机验收暂缓。Windows 数字签名为可选项，已接入，尚未实测。

验收依据为[实现方案 §20](../../architecture/implementation-plan.md#m9-打包与发布)、[资产格式 ADR](../../adr/0011-asset-formats.md)及[构建产物 ADR](../../adr/0017-build-artifacts.md)。

| 阶段 | 交付 | 状态 |
| --- | --- | --- |
| 01 | [Cook 可达资产规划](01-cook-plan.md) | Windows x64 MinGW 公共头独立编译通过，相关 CTest 3/3 |
| 02 | [项目 Cook 根与场景文档校验](02-project-cook.md) | Windows x64 MinGW 验证 |
| 02 后续 | [首批资产转换](03-cook-assets.md)及[外部 glTF 与预制体](14-external-gltf-prefab.md)、[瓦片地图](20-cooked-tilemaps.md)、[动画](24-animation-cook.md)和[材质实例](25-material-instances.md) | Windows x64 MinGW 验证，仍有资产类型待接入 |
| 03 | [Pak 写入、分块压缩、运行时读取与补丁挂载](04-pak-archive.md) | Windows x64 MinGW 验证，[增量补丁](12-pak-patches.md)和[发布版本记录](16-release-version.md)、[引擎版本提示](22-engine-version.md)通过 |
| 04 | [材质变体清单与 Vulkan 前向 PSO 预热](05-forward-variants.md)及 [Shipping 呈现](21-packaged-forward.md) | Windows 和 [Linux Vulkan](06-linux-acceptance.md) 通过；[D3D12 预热通过，Metal 待实机验证](23-native-pipelines.md)，[自定义片元](26-slang-fragments.md)通过 Windows 验证 |
| 05 | [Shipping 场景启动与用户目录](07-shipping-startup.md)及 [Unix 崩溃报告](19-unix-crash-report.md) | Windows Shipping 启动、[本地崩溃转储](10-windows-crash-dump.md)、[玩家设置与控制台](18-player-settings.md)和[静态游戏模块](15-static-game-modules.md)通过 |
| 06 | [统一打包命令](13-package-command.md)、[编辑器面板](17-editor-package.md)及 [Windows ZIP 包体](08-windows-package.md) | Windows 本机通过，签名未实测，Linux 与 macOS 已接入包体流程 |
| 07 | [Windows Shipping 示例发布验证](09-windows-shipping-samples.md) | 两个示例的 [Pak 包体](11-shipping-sample-paks.md)和[跨平台打包目标](27-portable-samples.md)通过本机独立目录验收 |
| 08 | [输入、UI 与双示例发布包](28-input-ui-shipping.md) | Windows Development 29/29，两个 Shipping ZIP 通过本机复验，干净机器待验收 |
| 09 | [双示例签名与公证参数](29-sample-signing.md) | Windows 缺失配置、签名工具失败和无签名打包通过检查，真实证书待验证 |
| 10 | [Windows 双示例验收包](30-windows-sample-kit.md) | 本机 SDL D3D11 与 Vulkan 共四个 ZIP 通过，干净机器待验收 |
| 11 | [Linux x64 发布验收](31-linux-validation.md) | Wayland 和 X11 本机通过，glibc 2.35 兼容性未通过 |

相关图形后端记录见 [M7 实机检查](../m7/README.md)。
