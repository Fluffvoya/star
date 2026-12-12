# 瓦片地图 Cook 与 Pak 加载

Cook 从渲染和碰撞组件追踪地图、同目录图块集和纹理。图块集引用转换为 GUID 文件名，运行时从 AssetManager 读取二进制文档。检查引用类型、调色板索引和图块字段。Shipping 禁用这里的松散文件加载，开发版保留目录参数。

Windows 本机 Development 的 editor-tests、scene-tests、cook-project-cli 和 vulkan-cooked-forward 全部通过。编辑器测试覆盖四项可达资产和无效索引。本次完整重建还发现旧版本断言放在没有填写版本的夹具中，已移至声明了 2.5.3 的项目测试中。

Shipping 的 scene-tests 使用真实压缩 Pak 验证精灵位置、实体地面及单向平台。首次切换到 Pak 后原先仅写 YAML 的三个测试失败，补充 Pak 夹具后全部通过。
