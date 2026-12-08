# M6 阶段 23 精灵图集资产与预览

- 日期：2026-12-04
- 实现分支：`feat/m6-asset-and-2d-gaps`
- 验证环境：Windows x64 MinGW-w64 16.2，Development

## 交付

### `.atlas` 资产

- `SpriteAtlasAsset` 保存图集页与命名矩形表。页记录名称、纹理 Guid 与像素尺寸；区域记录矩形、归一化轴心（0.5, 0.5 为居中、Y 轴向上）、九宫格边距（左、下、右、上）以及物理形状（None、Box、Circle）和以像素为单位的形状尺寸。
- 按 §10.3，源格式是 `.atlas` YAML（`Type: SpriteAtlas`），运行时格式是同一文档的二进制归档，因此运行时不解析 YAML。读写函数逐字段校验：页名与区域名唯一、矩形落在页内、轴心在 0–1、九宫格边距留出可拉伸中心、Box 需要两个正半宽、Circle 需要正半径。
- 按既定决策本轮只做 `.atlas`，不引入独立的 `.sprite` 资产；区域上的轴心、九宫格与物理形状已经覆盖 `.sprite` 需要携带的切片信息。

### 导入器与派生数据缓存

- `importSpriteAtlas` 解析并校验 `.atlas`，缓存写入的是二进制归档，命中时直接用归档读取器还原，不再解析 YAML。
- `importCachedSpriteAtlas` 的缓存键包含源哈希、导入器版本、meta 与平台；导入器名称或版本不匹配时报 `InvalidMeta`，缓存项无法读回为合法图集时重建。

### 渲染与场景

- `renderer::regionUv` 复用 `atlasRegion`，因此区域像素矩形与瓦片集得到完全一致的 UV；`regionSize` 与 `nineSliceMargins` 把像素换算成世界单位；`spriteFromRegion` 按轴心放置精灵，`size` 非零时覆盖作者尺寸。
- `SpriteRenderer2D` 增加区域名与 `pixels_per_unit`，两者已注册反射并可随场景 YAML 保存还原。图集区域提供矩形、轴心和像素尺寸，组件提供色调（含透明度）、层与层内顺序。
- `buildAtlasSpriteScene` 以对象的世界位置为轴心，将命名区域提取成 `renderer::Sprite`，解析区域 UV 并按页绑定渲染器纹理 ID，结果可直接交给 `buildSpriteMesh`。缺少图集、缺少区域、缺少页纹理分别报错并带上对象句柄与区域名。

### 编辑器模型与面板

- `SpriteAtlasEditorModel` 提供无界面的切片编辑：打开 YAML、增删改名区域、改矩形/轴心/九宫格/物理形状、导出 YAML。每次修改整体校验，失败时保留上一次的切片，供面板显示错误。
- `describeTexture` 生成纹理预览面板的数据模型：尺寸、mip 数、压缩格式标签、色彩空间、常驻字节数、通道选择，以及已格式化的面板行。
- `SpriteAtlasEditorPanel` 是面板本身：`Content/` 下双击 `.atlas` 打开，页表列出名称、纹理 Guid 与尺寸，切片列表支持选中、改矩形/轴心/九宫格、切换物理形状、增删改名，并可保存回 YAML。面板已接入编辑器的 `Content` 面板、窗口绘制循环，以及关闭与退出时的未保存提示。

## 与任务描述的差异

- `SpriteRenderer2D` 与 `buildSpriteScene` 来自阶段 21 的分支 `feat/m6-gap-closure`（本 PR 一并合入）。合并时保留它的 UV 直填字段作为低层入口，新增 `region` 与 `pixels_per_unit`；区域精灵改由 `buildAtlasSpriteScene` 提取，两者按参数类型区分。
- 仓库中没有 pak 打包器，也没有内容烘焙管线（资产按 DDC 键写入派生数据缓存）。因此“烘焙把图集纹理与精灵矩形表写入 pak”无法实现；当前形态是把二进制归档写入 DDC，图集页纹理仍由纹理导入器单独烘焙。
- 纹理预览目前只呈现数据模型（`describeTexture`），面板里还没有把烘焙后的纹理上传成 GPU 贴图并绘制缩略图，因为编辑器没有加载 DDC 纹理的通道。

## 验证

- `asset-tests`：`.atlas` 的 YAML 往返、二进制往返、按名查找，以及 9 类不一致文档（重名、矩形越界、页越界、九宫格边距超界、轴心越界、Box 尺寸为零、空页表、无效纹理 Guid、零尺寸矩形）的拒绝。
- `asset-pipeline-tests`：导入器拒绝越界区域、空输入、非法 YAML 与错误类型；缓存按平台与源内容分键，导入器版本或名称不匹配报 `InvalidMeta`。
- `renderer-tests`：区域 UV 与 `atlasRegion` 一致、像素到世界单位换算、九宫格边距、轴心放置与尺寸覆盖，以及提取结果能被 `buildSpriteMesh` 合批。
- `scene-tests`：`SpriteRenderer2D` 的 YAML 往返、`buildAtlasSpriteScene` 的放置/尺寸/层序/纹理绑定，以及缺少图集、缺少页纹理、缺少区域的错误码。
- `editor-tests`：切片增删改与校验失败时模型不变、YAML 导出后重新打开一致；纹理预览的 mip 数、格式标签、常驻字节数与通道。
- 编辑器面板通过完整构建验证，尚未在 Vulkan 实机上交互验证。
- 完整构建通过，`ctest` 23/23 全绿（7.37s）。

## 阶段边界

`.atlas` 只做图集页与矩形表，没有自动打包器，区域矩形由外部工具或编辑器写入。九宫格只保存并校验边距，拉伸成九个四边形属于精灵批处理的工作。物理形状只作为数据携带，尚未由 2D 物理系统生成碰撞体。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
