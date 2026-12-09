# M9 阶段 03 Pak 写入与挂载

- 日期 2026-12-09
- 实现分支 `feat/m9-pak-archive`

`star cook` 在原有烘焙目录中生成 `Game.pak`。Pak v1 使用 `STARPAK` 魔数、版本、标志及 TOC 范围。TOC 按 GUID 排列，记录资产类型、依赖、原始大小、内容哈希和块位置。每个块最多 256 KiB，默认 zstd，也可指定 LZ4，压缩无收益时按原字节存储。

运行时按 GUID 查询并读取资产，区间读取仅解压涉及的块并校验该块。`AssetManager` 用后挂载的包覆盖相同 GUID，已返回的旧句柄继续持有原版本。包内材质通过二进制归档解码，开发期松散文件仍使用原有路径。

Windows x64 MinGW Development 下，Asset 公共头独立编译通过。CTest 的 `asset-tests`、`asset-pipeline-tests`、`editor-tests`、`scene-tests` 和 `cook-project-cli` 通过 5/5。测试覆盖 zstd/LZ4、跨块读取、损坏和截断诊断、补丁覆盖、挂载时未完成的旧句柄及失败烘焙保留原 Pak。

已实现补丁包读取顺序。按两次 Cook 差异生成补丁、可选加密、发布版本号及正式平台启动验收仍待后续工作。Linux x64 和 macOS arm64 尚未验证。
