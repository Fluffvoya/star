# Star Engine 1.0 使用手册

第一次使用可跟做[入门教程](tutorials.md)，在项目副本上完成编辑、预览、Cook 和发布验证。
本手册按任务查询。随包的[架构方案](architecture/implementation-plan.md)和[决策记录](adr/README.md)
解释设计取舍，其中规划中的功能以实际版本为准。

| 你想做什么 | 从哪里开始 | 需要保留的文件 |
| --- | --- | --- |
| 编辑项目 | `start.cmd` 或 `bin/star-editor.exe` | 项目文件、Content、同名 .meta 和自定义源码 |
| 试运行成品 | `samples/` 中的 ZIP | 完整解压目录 |
| 开发游戏逻辑 | `game-module/` 和 `sdk/` | 模块源码、构建配置和项目中的模块声明 |
| 生成发布包 | `shipping.ps1` 和 `bin/star.exe package` | 发布 ZIP、对应版本的完整 Pak 和许可文件 |

从 Windows x64 开发包开始。把 ZIP 完整解压到可写目录后双击 `start.cmd`。
第一次启动使用 D3D11 Basic。进入编辑器后，在 **Hierarchy** 中应能看到 `Origin`。
这个场景只有一个 Transform，没有网格、灯光或游戏逻辑。想直接玩游戏，请先看第二节。

下面的 PowerShell 命令从解压后的引擎根目录执行。源码用户先按[完整构建指南](build.md)生成开发包。

## 1. 做一次可以验证的编辑

1. 关闭编辑器。复制整个 `starter`，保留场景旁的 `.meta`。选择一个尚不存在的目录名。
2. 用下列命令打开副本。启动日志应包含 `1 objects and 0 diagnostics`。
3. 在 **Hierarchy** 选中 `Origin`，在 **Inspector** 查看 Transform。
   点击 **Create Object** 新建对象。按 Ctrl+Z 撤销，再按 Ctrl+Y 恢复。
4. 按 Ctrl+S 保存当前场景，关闭并用同一命令重开副本。检查层级中有两个对象。
   双击 `start.cmd` 始终打开原模板，继续编辑副本请使用副本路径。
5. 在 **Play** 菜单开始运行，暂停后可用 **Step** 单步。**Stop** 返回编辑场景。
   若要保留模拟中的位姿，停止前对原场景已有的对象使用 **Keep Transform**，然后保存。

```powershell
Copy-Item ./starter ./my-game -Recurse
./bin/star-editor.exe --project=./my-game/starter.starproject --d3d11
```

用 **File → New Scene** 新建场景。在 **Content** 刷新并双击场景切换。
**Project → Project Settings** 可修改项目名称、版本、启动场景和模块列表。
点击 **Save Project** 后重启，让启动场景或模块变化生效。保存项目设置与 Ctrl+S 保存场景是两个操作。
**View → Reset Layout** 恢复默认布局，**Debug Layout** 将日志和统计放在下方。已有停靠布局从
`Saved/Editor/Layout.ini` 恢复。升级后若仍是原有布局，执行一次 **Reset Layout**。

按 Ctrl+Space 聚焦 **Content**，可按类型、名称或路径筛选，使用 **List** 和 **Grid** 切换视图。
**Hierarchy** 搜索时平铺匹配对象，清空搜索恢复父子树。点击底栏 **Output Log** 可按级别、分类和正文筛选日志。
**View → Scene Report** 显示当前场景、选择、撤销记录和设备信息。

### 视口和对象

| 操作 | 方法 | 检查结果 |
| --- | --- | --- |
| 找到对象 | 在 Hierarchy 选择对象，将焦点移回视口，按 F | 相机对准所选对象，Inspector 显示其组件 |
| 移动相机 | 在视口按住鼠标右键并用 WASD 飞行 | 观察角度或位置变化，对象的 Transform 保持不变 |
| 调整位姿 | 用 W、E、R 切换移动、旋转、缩放，拖动对应轴 | 在 Transform 中核对数值 |
| 修改名称 | 在 Inspector 的 Object Name 输入名称，按 Enter | Hierarchy 更新名称，Object ID 保持不变 |
| 添加组件 | 在 Inspector 下方打开 Add Component，选择可用类型 | 在 Components 展开新组件检查属性 |

找不到对象时先清空层级搜索。名称可以修改，排查同名对象时将鼠标停在 Object ID 上查看完整 GUID。
对象只有 Transform 时，视口中不会出现模型。运行预览时 Inspector 编辑的是预览副本，
**Keep Transform** 只带回所选对象的位姿，名称和其他组件的修改应在停止后完成。

### 自定义工作区

将以下内容保存为 UTF-8 文件 `studio.layout`，在编辑器启动命令后追加 `--layout=./studio.layout`。
文件相对于工作目录解析，每次指定都会重新应用。编辑后使用 **View → Reload Layout File**。
解析失败会保留当前工作区，悬停底栏 **Layout error** 或查看日志可了解原因。

```xml
<row first="74">
    <column first="70">
        <tabs><panel id="Scene"/></tabs>
        <tabs><panel id="Content"/><panel id="Console"/><panel id="Statistics"/></tabs>
    </column>
    <column first="40">
        <tabs><panel id="Hierarchy"/></tabs>
        <tabs><panel id="Scene Report"/><panel id="Inspector"/></tabs>
    </column>
</row>
```

这是受限标记语法。每个 `row` 左右排列两个子节点，`column` 上下排列两个子节点，
`first` 为第一个区域的整数百分比（10 到 90）。`tabs` 包含至少一个 `panel`，按上例使用双引号和自闭合标签。
每个面板名只可出现一次，区分大小写。未列出的面板可从 **View** 打开。
文件上限 64 KiB，最多 12 层分割、128 个面板。仅接受示例中的标签和属性。

### 接入 C++ 面板

在编辑器宿主创建 `EditorShell` 后、调用 `setLayoutFile` 前注册。以下函数接收宿主的 `shell`，
注册后可从 **View** 打开，或在布局中添加 `<panel id="Selection Tools"/>`。

```cpp
#include "editor-ui/editor_shell.hpp"

std::expected<void, star::editor::UiError> addSelectionTools(star::editor::EditorShell &shell) {
    return shell.registerPanel("Selection Tools", [](star::editor::PanelUi &ui, star::editor::EditorDocument *doc,
                                                     const star::editor::EditorShellStatus &) {
        if (doc && !doc->getSelection().empty() && ui.button("Clear selection")) {
            doc->clearSelection();
        }
    });
}
```

注册名同时用作标题，最长 80 字节。回调在 UI 线程绘制，`PanelUi` 提供标题、文本、按钮、复选框和输入框。
文档可能为空，运行预览时指向预览副本。只在本次调用内使用借用参数。注册和注销须在绘制之外进行，
卸载扩展代码前确认 `shell.unregisterPanel("Selection Tools")` 成功。当前接口供源码集成使用，
尚无第三方动态库自动发现、二进制兼容承诺或脚本执行。

## 2. 运行两款游戏

在 `samples` 分别解压 `star-platformer.zip` 和 `star-push-boxes.zip`。
进入各自含 EXE 的目录运行，保留同级的 Content、D3D12 和 DLL。
也可直接在引擎根目录运行开发版。

| 游戏 | 操作 | 自动检查 |
| --- | --- | --- |
| Platformer | A/D 或左右方向键移动，空格跳跃，R 重置，Esc 退出 | `./bin/star-platformer.exe --d3d11 --frames=12` |
| Push Boxes | WASD 移动并推动箱子，R 重置，Esc 退出 | `./bin/star-push-boxes.exe --d3d11 --demo --frames=300` |

两个 ZIP 是独立的 Shipping 程序。它们的源码位于包内 `source/samples/platformer` 和 `source/samples/push-boxes`，
不作为编辑器项目打开。开发包里的 `star-game.exe` 需要自己的游戏清单和 Pak，编辑请启动 `star-editor.exe`。

## 3. 项目与资产

项目文件是 YAML。下面是模板使用的最小配置。路径相对项目文件，带空格时给整个命令行参数加双引号。

```yaml
StarFile: Project
Version: 1
Name: Starter
EngineVersion: "1.0.0"
GameVersion: "0.1.0"
StartupScene: Content/start.scene
```

- `Version` 是文件格式版本。`GameVersion` 是你的游戏版本。旧项目出现引擎版本提示时，先备份项目、
  检查模块兼容性，再选择 **Use current engine version** 并保存。该操作不会迁移模块代码。
- 源资产及其同名 `.meta` 一起纳入版本控制。移动资产时一并移动元数据，避免改变引用所用的 GUID。
  复制成一个新的独立资产时避免重复使用原 GUID。保留 `Saved` 中需要的恢复数据，勿将本机缓存当作源资产。
- 在 **Content** 查看项目内容。可对支持的资源使用 **Create Tile Map** 或 **Bake Convex Collider**。
  Cook 从启动场景收集依赖，未被引用但需运行时加载的资产可在项目顶层用 `AlwaysCook` 列出
  32 位十六进制 GUID 字符串。检查生成的登记表确认资产已进入包体。

## 4. 接入 C++ 游戏模块

随包 `game-module` 是独立编译示例，包含 Actor、Score 和模块描述符。在匹配 SDK 的 MSVC x64 开发终端中打开 PowerShell，确认完整 LLVM 的 bin 在 PATH。
在已复制 my-game 的前提下执行以下命令。

```powershell
. ./environment.ps1
cmake -S ./game-module -B ./module-build -G Ninja -DCMAKE_BUILD_TYPE=Development `
    "-DStarEngine_DIR=$PWD/sdk/lib/cmake/StarEngine" "-DSTAR_MODULE_SUFFIX=.dll"
cmake --build ./module-build --target fixture
Copy-Item ./module-build/star-game-module.dll ./my-game/
```

关闭编辑器，在副本的项目文件顶层加入 `Modules: ["star-game-module.dll"]`，重开后检查模块日志。
模块仅注册类型，不会自动在场景中创建 Actor。修改代码后停止 Play，重新构建并更新项目中的 DLL，
使用 **Project → Reload Game Modules**。项目已配置编译命令时也可用 **Build and Reload**。

自己的 CMake 工程使用 `find_package(StarEngine CONFIG REQUIRED COMPONENTS Scene)` 并链接
`Star::Scene`。跨帧保存对象句柄或 GUID，组件查询返回的指针只在当前有效阶段使用。
遍历时将结构变更入队，卸载前释放旧模块回调和实例。Shipping 还需注册静态模块，见[构建指南](build.md)。

## 5. Cook 和更新

```powershell
./bin/star.exe cook --project ./my-game/starter.starproject --platform windows --config shipping
Get-ChildItem ./my-game/Build/windows/Cooked
```

检查 `asset-registry.yaml`、按 GUID 命名的派生文件和 `Game.pak`。Cook 失败时先看报错中的文件、
字段和 GUID，旧输出可能仍在，请核对退出码。生成可启动 ZIP 时先运行随包的 `./shipping.ps1`，使用包内源码及预编译依赖创建 Shipping 构建目录，
可在 **Project → Build and Package...** 填写绝对路径，或按[构建指南](build.md)使用命令行。

发布补丁前保存旧的完整 Pak，重新 Cook 得到新包，再执行
`./bin/star.exe patch ./base.pak ./updated.pak ./001.pak`。将结果放到游戏的
`Content/Patches/001.pak`。启动器先挂载 Game.pak，再按文件名顺序覆盖。删除资产需替换完整包。

## 6. 启动诊断

```powershell
./bin/star-editor.exe --project=./starter/starter.starproject --vulkan --frames=12
./bin/star-editor.exe --project=./starter/starter.starproject --d3d11 --frames=60 --screenshot=check.ppm
```

- Windows 默认按 D3D12、Vulkan、D3D11 尝试。显式参数只尝试指定后端。
  以日志 `RHI=vulkan tier=Modern` 或 `RHI=d3d11 tier=Basic` 为准。
  当前 D3D12 呈现接口不能提供编辑器和双示例所需的可采样渲染目标。Basic 不提供通用计算着色器。
- 找不到 DLL 或着色器时，先确认完整解压并保留 bin 下的子目录。遇到多窗口问题可加 `--single-window`。
  需要图形验证时另装 Vulkan 验证层，再加 `--validation`。
- 若项目打不开，先用原模板排除环境问题，再检查 YAML、启动场景和模块架构。
  以命令行启动可保留退出前日志。分享问题时附上命令、退出码、实际 RHI、显卡和场景诊断。
