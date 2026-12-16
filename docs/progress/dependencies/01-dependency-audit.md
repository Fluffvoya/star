# 跨平台依赖阶段 1 依赖盘点

[方案](../../architecture/cross-platform-dependencies.md)与首版依赖目录随本阶段提交。运行 `cmake -Dstrict=ON -P cmake/dependencies/Audit.cmake` 核对清单及仓库内许可。对已有 Ninja 树传入 `-Dtree=build/m9-main-dev` 可生成本地 dependencies/resolved.json，包含绝对路径，不随包发布。

严格检查通过。删除 SDL3 登记、破坏 EnTT 许可路径的两份临时清单分别被拒绝。m9-main-dev 和 m9-shipping 分别记录 46、26 条链接配置，均报告混用 M4、M8 和 M9 前缀。安装记录和实际链接分开记录，旧树没有统一 status 时不能恢复完整传递版本。本阶段不改变查找顺序。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
