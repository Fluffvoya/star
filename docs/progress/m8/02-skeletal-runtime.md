# M8 阶段 02 骨骼归档与 Ozz 采样

- 日期 2026-12-08
- 实现分支 `feat/m8-skeletal-runtime`

`STAR_BUILD_SKELETAL_ANIMATION` 启用骨骼动画。vcpkg overlay 固定 ozz-animation 0.16.0 及其源码哈希，许可证为 MIT。运行时使用采样、混合和局部到模型空间转换库。离线构建器链接至 AssetPipeline。上游 API 参考见 [ozz-animation](https://github.com/guillaumeblanc/ozz-animation/tree/0.16.0)。

资产管线将关节和关键帧烘焙为骨骼与动画归档，返回源关节到运行时关节的索引映射。运行时验证归档大小、标签和校验值，采样时检查骨骼匹配。校验值用于识别 Cook 产物损坏，加载入口面向由资产管线生成的归档。采样器拥有独立的工作缓冲区，可按角色分配给不同作业，支持权重混合、关节遮罩和叠加片段。

Windows x64 MinGW 上用 overlay 安装 ozz-animation，启用骨骼动画后通过 Animation 和 AssetPipeline 的公共头独立编译检查。CTest 的 `animation-tests`、`asset-pipeline-tests`、`platformer-verify` 三项均通过。骨骼专项覆盖烘焙、索引映射、局部到模型空间转换、遮罩、叠加以及损坏或不匹配的归档。Linux x64 和 macOS arm64 尚未验证。

本阶段的烘焙入口接收关节及关键帧数据。文件导入接线、动画图、IK 和角色渲染仍待后续阶段交付。
