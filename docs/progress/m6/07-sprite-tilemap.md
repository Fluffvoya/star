# M6 阶段 07 精灵图集与瓦片网格

- 日期：2026-12-03
- 实现分支：`feat/m6-sprite-tilemap`
- 验证环境：Windows x64 MinGW-w64 16.2，Development

## 交付

- Renderer 将图集内矩形转换为归一化 UV，并检查空区域和越界矩形。精灵按层、层内顺序、材质和纹理排序，支持按底边 Y 值排序。相邻兼容精灵共享同一批索引。
- `TileMap` 通过调色板定义瓦片区域和实体标记，用 32×32 区块缓存静态网格。修改瓦片后可只重建受影响区块，零号瓦片表示空格。

## 验证

- `renderer-tests` 通过，覆盖图集越界、绘制顺序与合批、Y 排序、边界区块、实体标记、删除瓦片和增量重建。
- `StarRendererPublicHeadersCheck` 通过独立编译。

## 阶段边界

本阶段生成 CPU 网格和绘制范围。RHI 精灵管线、瓦片编辑器、地图存档、物理碰撞构建及平台跳跃关卡仍待接入。未运行实际 GPU 渲染，Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
