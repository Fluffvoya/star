# M9 阶段 07 Windows Shipping 示例发布验证

- 日期 2026-12-12
- 报告分支 `docs/m9-windows-acceptance`

Windows x64 MinGW 的 Shipping 单体构建完成了 Platformer 和 Push Boxes。将各自的可执行文件、资源和 DLL 装入 ZIP 后，解压到独立目录，再以仅包含系统目录的 PATH 启动。

| 示例 | 玩法检查 | Vulkan 启动 |
| --- | --- | --- |
| Platformer | 脚本角色通关，编辑关卡往返成功 | RTX 5060 Laptop GPU 上呈现 12 帧 |
| Push Boxes | 箱子移动至 x=4.03846，播放 4 个空间音效，PCM 峰值 0.0625677 | RTX 5060 Laptop GPU 上呈现 12 帧，默认音频设备启动 |

本次使用现有 Windows 开发机上的独立目录。示例仍走原有松散资源入口。正式的 Pak 示例包、Windows 干净机器、签名和转储实测仍待完成。
