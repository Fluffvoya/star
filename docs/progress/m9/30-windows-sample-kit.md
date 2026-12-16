# M9 阶段 10 Windows 双示例验收包

2026-12-16，分支 `test/m9-windows-release`。本轮在 Windows x64 MinGW 开发机复验。
按维护者安排，Windows 干净机器待验收，Linux 和 macOS 实机验收暂缓。

## 构建与复验

在启用双示例的单体 Shipping 构建中，按[示例打包说明](27-portable-samples.md)配置运行库、
许可证和新的输出目录。构建 `StarWindowsSampleKit` 会先打包两个游戏，再生成
[SHA-256 清单并复制验收脚本](../../../cmake/WindowsSampleKit.cmake)。两种配置使用不同目录。

将同一目录下的两个 ZIP、`sample-hashes.json` 和 [verify_windows_samples.ps1](../../../tests/verify_windows_samples.ps1)
复制到测试机。在该目录的 PowerShell 中运行 `./verify_windows_samples.ps1 -RequireHashes`。
保留系统版本、驱动信息、是否安装开发工具及完整输出。清单用于核对传输完整性，不能替代签名。

脚本在解压前核对两个 ZIP，随后在新的临时目录中仅使用系统 PATH。每个游戏都要通过玩法检查、
12 帧呈现和缺包检查。缺包时需同时返回 1 并报告无法打开示例 Pak，随后恢复文件。
单独修改 Push Boxes ZIP 副本后，脚本在运行 Platformer 前即报告哈希不匹配。

## 本机结果

| STAR_PORTABLE_SAMPLES | 实测呈现输出 | Platformer | Push Boxes |
| --- | --- | --- | --- |
| ON | SDL direct3d11 | 到达终点、关卡往返、12 帧、缺包通过 | 箱子 x=4.03846、4 个空间音效、12 帧、缺包通过 |
| OFF | Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU | 同上 | 同上 |

四个 ZIP 均未签名，额外随包收集了 SDL3 和 xxHash 许可证。SDL 路径只验证了示例使用的 SDL 渲染驱动。

Windows Development 最后一轮 CTest 29/29 通过。首轮缺少调试版 FreeType 和 Vulkan 验证层路径，
补齐后相关测试通过。`jobs-worker-count` 曾在输出 PASS 后超时，单项重复运行时第二次也超时。
该退出问题仍需独立排查。
