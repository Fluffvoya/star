# M8 阶段 06 Signal Run 示例与 Vulkan 验收

- 日期 2026-12-08
- 实现分支 `feat/m8-showcase`

Signal Run 提供开始、设置、退出主菜单，以及切换中英文和播放速度的设置菜单。开局后 HUD 显示信标计数，收集四个信标后显示完成状态。鼠标、键盘与手柄可操作菜单，游戏支持 A/D 和方向键移动。

构建时将示例骨骼和两段动画烘焙为运行时归档。动画图在 Idle 和 Walk 间渐变，角色控制消耗根位移，按播放区间收集脚步事件。示例用关节姿态绘制角色。UI 文件、样式和字符串表可在运行时通过 F5 重新读取，解析失败时保留现有文档。

Windows x64 MinGW Development 的 `animation-tests`、`ui-tests`、`m8-showcase-verify` 均通过。脚本验证手柄打开设置、中文设置排版、键盘返回、鼠标开始、步行动画与 HUD。RTX 5060 Laptop GPU 上启用 Vulkan 验证层及同步验证，示例呈现 360 帧，收集四个信标并使用 `zh-CN`，日志无验证错误。

```powershell
cmake -S . -B build/m6-win-dev -DSTAR_BUILD_GAME_UI=ON -DSTAR_BUILD_SKELETAL_ANIMATION=ON
cmake --build build/m6-win-dev --target StarM8Showcase
ctest --test-dir build/m6-win-dev -R '^m8-showcase-verify$' --output-on-failure
& build/m6-win-dev/bin/star-m8-showcase.exe --demo --frames=360 --validation
```

构建前需配置带 Slang 的 Vulkan 样例路径，运行时 DLL 和 Vulkan 验证层参见 [Windows 构建指南](../../windows-build.md)。Windows 默认尝试系统微软雅黑，也可用 `--cjk-font=<字体文件>`。可用 `--font=<字体文件>` 指定首选字体。Linux x64 复验见 [Linux 验收](10-linux-acceptance.md#m8-动画与游戏-ui)，macOS arm64 仍待验收。
