# M6 阶段 19 瓦片地图编辑器

- 日期：2026-12-04
- 实现分支：`feat/m6-editor-tilemaps`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU

## 交付

- 在 Star Editor 的 Content 面板右键瓦片集，选择 **Create Tile Map**。保存后可从同一面板双击地图重新打开。
- 地图窗口支持多图层、画笔、橡皮、连通区域填充、两角矩形、瓦片拾取、缩放和碰撞标记。退出编辑器时会提示保存未保存的地图。
- `.tileset` 记录图集 Guid、图集尺寸、瓦片像素矩形、RGBA 色调和碰撞标记。`.tilemap` 引用同目录的瓦片集并保存图层。两个资产沿用版本化 YAML 与派生二进制归档。
- 运行时可用 `TileMap::fromAsset` 将任意一层载入 32×32 区块，使用瓦片集的 UV、色调和碰撞属性。

## 复验

将下列内容保存为项目 `Content/Terrain.tileset`。预览使用瓦片色调。运行时将 `Atlas` 替换为项目实际纹理的 Guid，并传入对应的精灵纹理绑定。

```yaml
Type: Tileset
Version: 1
Properties:
  Atlas: 1234567890abcdef1234567890abcdef
  Width: 32
  Height: 16
  Tiles:
    - {Name: Stone, Rect: [0, 0, 16, 16], Solid: true, Tint: 3497753087}
    - {Name: Grass, Rect: [16, 0, 16, 16], Tint: 1053385471}
```

- 实机已从瓦片集创建地图，在两个图层绘制并保存，重启编辑器后从磁盘重开。另验证矩形绘制、连通区域填充、碰撞标记和重新保存。
- `asset-tests` 覆盖 YAML 与二进制往返、路径限制及图集边界。`renderer-tests` 覆盖从指定图层生成网格并保留 UV、色调和碰撞标记。公共头检查通过。

## 阶段边界

编辑器画布以色调预览瓦片。图集纹理预览、自动瓦片规则及 Scene 瓦片渲染组件尚未接入。平台跳跃示例保留原有文本关卡与试玩内编辑入口。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
