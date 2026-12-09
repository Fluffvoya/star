# M9 阶段 01 Cook 可达资产规划

- 日期 2026-12-09
- 实现分支 `feat/m9-cook-graph`

AssetPipeline 从 `AssetDatabase` 定位启动场景和始终烘焙项，再沿扫描器提供的直接引用收集传递依赖。每个可达 GUID 只扫描一次，引用循环可以保留，重复依赖会合并。可达资产、依赖和未引用项均按 GUID 排序，主资产和子资产分别记录。

缺失的必需引用会终止规划，缺失的可选引用会跳过。引用诊断保留来源路径、资产及对象 GUID、类型、字段路径和目标 GUID。扫描器返回校验错误时，规划器补充源资产定位。整个规划过程只读。

Windows x64 MinGW Development 下，资产管线、运行时资产及序列化测试目标构建通过，AssetPipeline 公共头独立编译通过。CTest 的 `asset-pipeline-tests`、`asset-tests` 和 `serialization-tests` 通过 3/3。新增测试覆盖传递依赖、子资产、重复根、引用循环、未引用项、缺失引用和扫描器诊断。

项目配置、各资产类型的扫描和严格校验、平台转换及 Pak 读写由后续阶段接入。Linux x64 和 macOS arm64 尚未验证，三平台 Shipping 包启动留待发布验收。
