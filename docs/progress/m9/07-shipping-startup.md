# M9 阶段 05 Shipping 场景启动与用户目录

- 日期 2026-12-12
- 实现分支 `feat/m9-game-launcher`

Cook 在 Game.pak 内写入版本化游戏清单，记录项目名与启动场景 GUID。独立 `star-game` 从可执行文件所在包体读取 Pak，挂载后以严格模式加载场景，进入 World 播放生命周期。用户日志和 YAML 配置放在操作系统用户数据目录。Windows 启动器注册本地 minidump 处理程序。

在 Windows x64 MinGW 的 Shipping 配置中构建了单体引擎和启动器。从临时包体目录执行 `--verify`，成功加载 Pak、执行场景 tick、读取用户配置并写入用户日志。移走 Game.pak 后启动返回失败。启动测试的工作目录与包体目录不同。

启动器现阶段涵盖场景生命周期。画面呈现、游戏模块接入、正式依赖打包和崩溃转储实测仍待完成。验收范围为 Windows。
