# M9 阶段 01 Cook 可达资产规划

- 日期 2026-12-09
- 实现分支 `feat/m9-cook-graph`

`planCook` 从 `AssetDatabase` 中定位启动场景和始终烘焙的 GUID，逐个扫描可达资产。扫描器提供直接引用，可标记可选字段；规划器记录已解析依赖、去重循环和重复引用，并列出未被引用的主资产及子资产。可达条目及其依赖统一按 GUID 排序。

缺失的必需引用会使规划失败。返回的诊断包含已知的来源路径、资产及对象 GUID、类型、字段路径和目标 GUID。扫描器可返回严格校验错误，规划器补充源资产定位。规划过程只读，不写入烘焙目录。

阶段 02 将接入项目配置、各资产类型的依赖扫描、严格校验和实际转换。阶段 03 将接入 Pak 写入及运行时加载。

## 验证

Windows x64 MinGW Development 配置下，`StarAssetPipelineTests`、`StarAssetPipelinePublicHeadersCheck`、`StarAssetTests` 和 `StarSerializationTests` 构建通过。CTest 的 `asset-pipeline-tests`、`asset-tests` 和 `serialization-tests` 通过 3/3。资产管线测试覆盖跨层依赖、子资产、重复根、引用循环、未引用项、缺失可选项、缺失必需项和扫描器诊断。

Linux x64、macOS arm64 和三平台 Shipping 包启动留待后续阶段验证。
