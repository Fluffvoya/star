# 两个 Shipping 示例接入 Pak

- 实现分支 `feat/m9-pak-samples`

Platformer 和 Push Boxes 在构建时把地图、输入定义、动画和 SPIR-V 按示例实际需要写入 Pak。Windows 包体使用 `Content/Game.pak`。Shipping 从包中读取随游戏发布的资源，Development 保留原有松散文件工作流。生成式像素和音效仍由游戏代码创建。

Windows x64 MinGW 的两个 Shipping 玩法测试通过。分别生成 ZIP 并解压到独立目录，从仅含系统目录的 PATH 启动后，两者均通过玩法脚本并各自在 RTX 5060 Laptop GPU 上呈现 12 帧。移走包中的 Game.pak 后，两者均以退出码 1 报错。

该次验证在本机完成。仍待独立干净 Windows 机器验收。
