# Windows Shipping 崩溃转储验收

- 实现分支 `test/m9-windows-crash-dump`

Windows x64 MinGW 的 Shipping 单体构建通过真实异常进程检查。测试启动独立包体，等启动场景加载后触发未处理的 Windows 异常，并检查隔离的用户日志目录中恰有一个带有效 MDMP 文件头的转储。测试入口只在测试可执行文件中编译。转储写入失败时，启动器移除不完整的文件。

同次检查覆盖正常 Pak 启动及缺失 Pak 时的失败返回。
