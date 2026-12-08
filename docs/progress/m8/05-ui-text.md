# M8 阶段 05 游戏 UI 文字与本地化

- 日期 2026-12-08
- 实现分支 `feat/m8-ui-text`

FreeType 提供轮廓和字形度量，HarfBuzz 按可用字体分段排版 UTF-8 文字，msdfgen 生成并缓存 MSDF 字形。UI 按布局和裁剪范围生成背景与文字顶点所需的矩形。字符串表支持语言键和后备语言，UI 资产通过 `@key` 引用。实现依赖见 [HarfBuzz FreeType API](https://harfbuzz.github.io/harfbuzz-hb-ft.html) 和 [msdfgen](https://github.com/Chlumsky/msdfgen)。

MinGW 的 msdfgen 动态构建缺少轮廓 API 导出，改用固定版本的核心静态 overlay。Windows x64 MinGW 上 UI 公共头独立编译及 `ui-tests` 通过。验收设置 `STAR_TEST_CJK_FONT=C:/Windows/Fonts/msyh.ttc`，验证混排文本依次使用拉丁字体和 CJK 回退、生成非空字形并保留 UTF-8 字节位置。测试还覆盖缓存复用、无效 UTF-8 和字符串表回退。

当前字形页面固定容量，页面满时返回错误。文字运行时提供单行排版。BiDi 和运行时样例渲染分别在后续规划和阶段中验收。Linux x64 和 macOS arm64 尚未验证。
