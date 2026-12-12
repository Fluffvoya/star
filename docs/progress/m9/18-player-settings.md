# 发布版用户设置与控制台

启动器先读取用户目录的 settings.yaml，再读取由游戏管理的 player.yaml。游戏可通过 CVarRegistry 读写 Game.Quality、Game.Volume 和 Game.Jump、Game.Left、Game.Right 三个 SDL 扫描码。正常结束时校验范围，再用同目录临时文件替换玩家设置。原有 settings.yaml 不会被重写。游戏模块负责在渲染、混音和输入处理中消费对应值。

启动控制台默认关闭。带 --console 启动后可输入 show、Game.Volume=0.25 等赋值和 play。配置启动器时使用 -DSTAR_GAME_CONSOLE=OFF 可移除控制台代码。

Windows 单体 Shipping 测试从隔离包体启动，跨进程读回画质 3、跳跃键 40、音量 0.25。越界音量导致启动失败，原文件哈希不变。补丁覆盖、缺包退出和真实异常转储检查一并通过。
