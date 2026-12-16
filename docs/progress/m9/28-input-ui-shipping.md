# M9 阶段 08 输入、UI 与双示例发布包

2026-12-16，分支 `feat/m9-finish-cook`。

项目 Cook 支持 `.input` 输入映射。启用 `STAR_BUILD_GAME_UI` 后，可通过 `AlwaysCook` 收集
`.ui` 布局、`.strings` 语言表、`.uss` 样式表和 `.ttf`、`.otf` 字体。样式表在烘焙时解析变量。
字体预热 24 像素的可打印 ASCII 字符，保留字体数据以便运行时排版和补充其他字形与字号。
字体缓存按平台和格式版本区分。项目应选用允许嵌入和分发的字体。

两个示例在构建 Pak 时验证输入映射，Platformer 还验证精灵动画。Shipping 按原逻辑名称加载二进制归档，
Development 仍读取松散 YAML。示例 Pak 头记录项目版本。Platformer 的地图仍按示例自己的文本格式读取。

## Windows 验证

Windows x64 MinGW Development 通过 29/29 项 CTest，包括公共头、输入、UI、项目 Cook、补丁、玩家设置、
崩溃转储和 Vulkan 预热。新增的 `cook-input-ui` 检查五类资产登记、重复烘焙的 Pak 哈希和错误样式对旧包的保护。

将[验收脚本](../../../tests/verify_windows_samples.ps1)与两个 ZIP 复制到 Windows 测试机后，在 PowerShell 中运行
`./verify_windows_samples.ps1 -PackageDirectory .`。脚本输出 ZIP 哈希，在新的临时目录中解压并仅保留系统 PATH，
验证玩法、12 帧呈现和临时移走 Game.pak 后的启动失败。脚本保留解压目录以便检查。

| 示例 | 本机玩法检查 | Vulkan 呈现 | 缺包退出码 |
| --- | --- | --- | --- |
| Platformer | 到达终点，编辑关卡往返通过 | RTX 5060 Laptop GPU，12 帧 | 1 |
| Push Boxes | 箱子到达 x=4.03846，播放 4 个空间音效 | 同一 GPU，12 帧 | 1 |

此轮在开发机执行。无开发环境的独立 Windows 机器仍待验收。未使用发布签名证书，未复验 Linux 或 macOS。
