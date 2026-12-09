# M9 阶段 02 项目 Cook 根与场景文档校验

- 日期 2026-12-09
- 实现分支 `feat/m9-cook-project`

项目配置新增 `AlwaysCook` GUID 列表，旧项目省略该项时沿用空列表。Cook 项目入口以 `Content/` 为资产根，读取 `StartupScene` 和 `AlwaysCook`，扫描 `.meta` 后调用阶段 01 的可达资产规划器。启动场景路径必须位于 `Content/`，缺失根资产和扫描失败会返回项目或资产路径及字段信息。

场景 YAML 和二进制的严格加载校验文档顶层字段，允许已知的 `Scene.Name`，拒绝尚未接入的场景设置。预制体严格加载同样拒绝未知顶层字段。编辑期保留模式继续往返保存这些字段。

Windows x64 MinGW Development 下，EditorCore 公共头独立编译通过。CTest 的 `editor-tests`、`scene-tests` 和 `asset-pipeline-tests` 通过 3/3。验证覆盖 `AlwaysCook` 往返、越界启动场景、缺失根资产和场景及预制体的严格加载诊断。

本次接入项目根资产和场景文档校验。后续仍需接入各资产类型的依赖扫描、目标平台转换、烘焙缓存和命令行，届时再验收端到端 Cook。Linux x64 和 macOS arm64 尚未验证。
