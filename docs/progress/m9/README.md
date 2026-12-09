# M9 打包与发布

验收依据为[实现方案 §20](../../architecture/implementation-plan.md#m9-打包与发布)、[资产格式 ADR](../../adr/0011-asset-formats.md)及[构建产物 ADR](../../adr/0017-build-artifacts.md)。

| 阶段 | 交付 | 状态 |
| --- | --- | --- |
| 01 | [Cook 可达资产规划](01-cook-plan.md) | Windows x64 MinGW 公共头独立编译通过，相关 CTest 3/3 |
| 02 | [项目 Cook 根与场景文档校验](02-project-cook.md) | Windows x64 MinGW 验证 |
| 02 后续 | [Cook 命令与首批资产转换](03-cook-assets.md) | Windows x64 MinGW 验证，仍有资产类型待接入 |
| 03 | [Pak 写入、分块压缩、运行时读取与补丁挂载](04-pak-archive.md) | Windows x64 MinGW 验证 |
| 04 | 着色器变体清单与对应后端的 PSO 预热 | 待实现 |
| 05 | Shipping 启动、用户目录、配置和本地崩溃报告 | 待实现 |
| 06 | 三平台包体布局、依赖和许可证收集、签名及公证流程 | 待实现 |
| 07 | 两个示例在三平台的干净机器验收 | 待验收 |

三平台验收依赖 [M7 对应图形后端的实机检查](../m7/README.md)。阶段 07 记录实际运行的后端，以及各平台的构建、签名和启动结果。
