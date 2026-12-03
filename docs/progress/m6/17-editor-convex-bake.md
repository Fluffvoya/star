# M6 阶段 17 编辑器凸包烘焙

- 日期：2026-12-04
- 实现分支：`feat/m6-editor-convex-bake`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU

## 交付

- 从 Star Editor 的 Content 面板右键模型，选择 **Bake Convex Collider**。可设置凹度、凸包和顶点上限、采样量、搜索参数及随机种子。
- 烘焙会合并渲染接缝处位置完全相同的顶点，再验证网格闭合性。CoACD 分解与派生数据写入在后台执行。用相同网格与参数再次烘焙可复用缓存。
- 成功后保存到 `Content/Colliders/<模型 Guid>.smdl`。文件中每个网格部分对应一个凸包。编辑器显示凸包数量、缓存状态和产物路径，烘焙失败时显示错误。

## 验证

- 实机从 Content 面板烘焙闭合 OBJ，首次保存一个凸包。再次烘焙命中缓存，修改种子后重算。开放 OBJ 显示闭合性错误。
- `asset-pipeline-tests` 覆盖跨渲染接缝合并、烘焙缓存和产物序列化。Jolt 从解码后的凸包创建复合碰撞体，射线命中凹形网格两条边并穿过凹口。
- `editor-tests`、`physics-tests` 和公共头检查通过。

## 阶段边界

场景绑定仍需单独接入。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
