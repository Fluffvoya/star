# 里程碑阶段报告

| 里程碑 | 阶段索引 | Linux x64 验收 | Windows x64 MinGW 验收 |
| --- | --- | --- | --- |
| M0 | [基础设施](m0/README.md) | [总体验收](m0/23-completion.md) | [Windows 验收](m0/24-windows-acceptance.md) |
| M1 | [反射与序列化](m1/README.md) | [生成器与联合验收](m1/03-generated-reflection.md) | [Windows 验收](m1/04-windows-acceptance.md) |
| M2 | [RHI 与 Vulkan](m2/README.md) | [Vulkan 呈现与抓帧](m2/09-vulkan-textured-mesh.md) | [Windows 验收](m2/10-windows-acceptance.md) |
| M3 | [Gameplay 框架](m3/README.md) | [独立游戏模块与 Linux 验收](m3/07-game-module-acceptance.md) | 尚未验证 |
| M4 | [资产管线与 3D 渲染基础](m4/README.md) | [M4 收尾与验收核对](m4/26-m4-completion.md) | [Windows 实机基线](m4/19-windows-acceptance.md) |
| M5 | [编辑器第一版](m5/README.md) | [Linux Vulkan 阶段记录](m5/README.md) | [Windows Vulkan 实机验收](m5/18-windows-acceptance.md) |
| M6 | [物理、音频、输入、2D](m6/README.md) | [物理、音频与两个示例](m8/10-linux-acceptance.md#m6-物理音频与-2d) | [M6 收尾与 Windows 复验](m6/24-m6-completion.md) |
| M7 | [图形后端](m7/README.md) | [Vulkan 呈现与 GPU 剔除](m7/06-vulkan-gpu-culling.md) | [Windows 双后端验收](m7/08-windows-acceptance.md) |
| M8 | [动画与游戏 UI](m8/README.md) | [动画、游戏 UI 与 Signal Run](m8/10-linux-acceptance.md#m8-动画与游戏-ui) | [混合节点与 Windows 总验收](m8/09-authored-blends-and-acceptance.md) |
| M9 | [打包与发布](m9/README.md) | [Linux 发布验收](m9/31-linux-validation.md) | [Windows 双示例验收包](m9/30-windows-sample-kit.md)，干净机器待验收 |
| M10 | [D3D11 后端与稳定化](m10/README.md) | [Vulkan 回归](m9/31-linux-validation.md)，D3D11 不适用 | 见各阶段实测记录 |

各报告记录对应阶段的交付范围和实测结果。Windows 上复验时参照 [构建与测试指南](../windows-build.md)。

新增报告放在对应的里程碑目录，文件名沿用 `NN-topic-slug.md`，按阶段递增编号。标题标注里程碑和阶段，正文记录日期、实现分支、交付、验证结果和阶段边界，并更新该里程碑的索引。
