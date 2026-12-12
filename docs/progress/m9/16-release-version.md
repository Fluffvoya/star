# 发布版本号

- 实现分支 `feat/m9-release-version`

`.starproject` 的 `GameVersion` 使用三个 0 到 65535 的整数组成，默认值为 `0.1.0`。Cook 将版本写入 Pak v2 头部和游戏清单。读包器继续支持 Pak v1，增量补丁保留更新后包体的版本。

`star package` 用项目版本重新配置 Shipping 构建，将版本写入 Windows 可执行文件资源或 macOS 的 Info.plist。Windows 本机用版本 `3.4.5` 打包自定义模块项目，解压后核对了可执行文件和 Pak 头部，启动验证通过。资产、编辑器和 Cook CLI 测试通过 3/3。macOS 包体版本待原生验收。
