# M9 阶段 09 双示例签名与公证参数

2026-12-16，分支 `feat/m9-sample-signing`。

[示例打包目标](../../../cmake/StarSamplePak.cmake)现在向平台脚本传递可选签名配置。
在 Shipping 构建目录中配置下列 CMake 缓存变量，再构建 `StarPlatformerPackage` 和
`StarPushBoxesPackage`。全部留空时沿用无签名流程。每次发布使用新的 `STAR_SAMPLE_PACKAGE_DIR`。

- Windows 同时设置 `STAR_SAMPLE_SIGNTOOL` 和 `STAR_SAMPLE_SIGNING_THUMBPRINT`，
  可用 `STAR_SAMPLE_TIMESTAMP_URL` 指定时间戳服务。[Windows 脚本](../../../cmake/PackageWindowsGame.cmake)
  签名后执行验签，成功后才生成 ZIP。
- macOS 设置 `STAR_SAMPLE_SIGNING_IDENTITY`。提交公证时另设 `STAR_SAMPLE_NOTARY_PROFILE`，
  值为钥匙串中的配置名称。[macOS 脚本](../../../cmake/PackageUnixGame.cmake)在公证后装订并重新归档。

## Windows x64 MinGW 实测

仅配置证书指纹时 CMake 拒绝配置。指定不存在的签名工具后，Platformer 在签名步骤失败，
输出目录没有发布该 ZIP。清空两项后双示例均成功打包。

[独立目录检查](../../../tests/verify_windows_samples.ps1)通过。Platformer 到达终点并完成关卡往返，
Push Boxes 将箱子推至 x=4.03846 并播放 4 个空间音效。两个示例均在 RTX 5060 Laptop GPU 上
呈现 12 帧，移走 Game.pak 后均退出并返回 1。

本轮使用 Windows 开发机，未使用真实签名证书。Linux 与 macOS 实机验收暂缓。
