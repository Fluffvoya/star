# M5-18 编辑器工作区与 Windows x64 验收

- 日期：2026-12-03
- 分支：`feat/m5-windows-editor`
- 环境：Windows 11 26H2（26300.9974）、x64 MinGW-w64 GCC 16.2.0、CMake 4.4.2、Ninja 1.13.2、`win-dev`、vcpkg `x64-mingw-dynamic`。
- 实际图形后端：Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU，启用 Khronos 验证层和同步验证。

## 工作区

- 编辑器采用深色配色，用高亮区分选中对象、活动标签和主要操作。场景居中，左侧是层级，右侧是全高检视器，下方可切换内容、控制台和统计。已有停靠布局会加载，`View > Reset Layout` 可恢复默认布局。
- `Save Scene` 与播放、暂停、单步和停止均在顶部工具栏。场景名旁显示未保存标记、运行状态和保存或构建错误。项目设置和模块构建、重载集中在 `Project` 菜单。
- 检视器的属性名称位于值左侧，`Add Component` 下拉框固定在底部。场景视口将透视和正交相机收在同一个控件中，悬停可查看相机快捷键。

## Windows 实测

| 项目 | 结果 |
| --- | --- |
| 停靠、原生窗口和单窗口模式 | 最大化和还原主窗口后，停靠面板和场景视口继续呈现。打开、关闭独立的 `Project Settings` Win32 窗口后，主窗口继续绘制。`--single-window` 重开已保存场景并绘制 120 帧。 |
| 场景编辑和保存 | 从内容浏览器拖入 OBJ，在视口拖动变换操纵器，通过检视器添加 Camera，并用快捷键撤销、重做。保存后的场景文件包含所选模型的 GUID、修改后的坐标及 Camera 组件。 |
| 编辑器内运行 | 工具栏可进入游戏相机，暂停、单步、继续和停止。停止后回到编辑视口。 |
| 构建与重载 | `Project > Build and Reload` 在路径含空格的 CMake + Ninja 构建目录中运行，并在控制台记录构建与重载结果。成功重载后保留未保存的对象、组件、变换和选择。 |
| 失败回滚 | 构建发布启动失败的测试 DLL 后，编辑器恢复上一版本的模块。未保存内容与选择仍在，可继续撤销、重做和进入 PIE。`editor-tests` 另覆盖双模块回滚和恢复快照。 |
| Windows Development CTest | 22/22 通过，包含三个 Windows Vulkan 专项及通用 Vulkan 场景和三角形呈现测试。 |
| Vulkan 验证 | 编辑器主窗口、原生项目设置窗口和场景视口测试期间，日志无 Vulkan 验证层错误。 |

三角形呈现样例现在以 Vulkan 标志创建 SDL 窗口。SDL 需要该标志才能为样例创建 Vulkan surface。

复验使用 [Windows 构建与测试指南](../../windows-build.md)，配置时启用 `STAR_TEST_WINDOWS_VULKAN` 和 `STAR_TEST_VULKAN`。本阶段覆盖 Windows x64 MinGW Vulkan。Windows MSVC、D3D12、D3D11 和 macOS Metal 仍待验证，历史报告中的 Linux 合成器撕裂问题仍以对应环境的实测为准。
