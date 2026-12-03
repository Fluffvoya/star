# M6 阶段 08 RHI 精灵渲染

- 日期：2026-12-03
- 实现分支：`feat/m6-sprite-renderer`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，NVIDIA GeForce RTX 5060 Laptop GPU，Vulkan

## 交付

- 新增 `SpriteRenderer`，通过 RHI 上传 RGBA8 图集和可复用的索引几何，在现有渲染通道内绘制精灵批次。管线使用最近邻采样、透明混合和每次绘制的相机范围及位置偏移。
- 精灵着色器由 Slang 生成并验证 SPIR-V，使用与 RHI 布局匹配的组合纹理采样器。几何、图集和管线资源由对应实例管理。

## 验证

- `sprite-vulkan` 在 NVIDIA Vulkan 适配器绘制两个图集页并回读像素，验证 UV、变换、层顺序和透明混合。启用 Vulkan 验证层及同步验证后复验通过。
- `renderer-tests` 和 `StarRendererPublicHeadersCheck` 通过。

## 阶段边界

当前使用一条透明混合管线逐批绑定图集。材质变体、瓦片编辑和平台跳跃示例后续接入。Linux x64、macOS arm64、Windows MSVC 和其他 GPU 未验证。
