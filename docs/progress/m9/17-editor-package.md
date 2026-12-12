# 编辑器构建与打包

启用资产管线后，在编辑器 Project 菜单打开 Build and Package，指定已配置的 Shipping 构建目录和输出目录。相对目录以当前项目为基准。运行库搜索路径、许可证列表沿用 [命令行参数](13-package-command.md)，建议填写绝对路径。

面板以独立参数启动同目录的 star package，与项目编译共用异步输出、退出等待和互斥机制。打包完成后显示结果，不触发模块重载。

Windows 本机编译 StarEditor 和 StarTool，打开包含自定义类型的项目运行五帧，场景诊断为零。首次未配置 Vulkan 验证层，补齐路径后 cook-project-cli 和 vulkan-cooked-forward 两项通过。未手动点击面板执行完整打包，命令行包体验证见[版本报告](16-release-version.md)。
