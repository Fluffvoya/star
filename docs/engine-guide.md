# Star Engine 1.0 使用手册

第一次安装从下方开始。想边做边学，打开[实战教程](tutorials.md)。本手册以 Windows x64 开发包为例，
命令在含 `start.cmd` 的目录中用 PowerShell 执行。示例的 `./` 均从这里起算。

| 任务 | 查阅 |
| --- | --- |
| 选择安装方式、检查环境 | [安装与首次启动](#install) |
| 建项目、编辑、预览、扩展面板 | [编辑器](#editor) |
| 试玩与查找示例源码 | [示例游戏](#samples) |
| 管理引用与项目设置 | [项目与资产](#assets) |
| 创建、查询、组合和销毁对象 | [对象手册](#objects) |
| 给对象添加功能 | [全部内置组件](#components) · [二维物理](#physics2d) · [三维物理](#physics3d) · [声音](#audio) |
| 编写自己的组件和对象 | [游戏模块](#modules) · [完整代码](tutorials.md#native) |
| 制作游戏包、更新与排错 | [发布](#release) · [启动诊断](#diagnosis) |
| 查一个 C++ 类型属于哪个模块、负责什么 | [公共类和结构体索引](#types) |

<a id="install"></a>

## 安装与首次启动

### 选择安装内容

- **编辑项目**需要完整开发包。准备 Windows x64、可运行 D3D11 的图形桌面、可写目录。
  `samples` 下的游戏 ZIP 只适合试玩。开发包按目录部署，可以将不同版本并排解压。
- **编译游戏代码或打包**还需要安装 Visual Studio Build Tools 的 C++ 桌面开发工具，
  选择 MSVC x64/x86 和 Windows SDK。对照包内 `toolchain.txt` 确认 MSVC 完整版本。
  安装完整 LLVM，将含 `clang.exe` 的 bin 加入 PATH，重开 x64 Native Tools Command Prompt，
  输入 `powershell`。SDK 会校验编译器版本、目标架构和 Development 配置。
- **只有源码**时，先按[完整构建指南](build.md)准备 MSVC 19.40+、LLVM 18+、Git、独立 CMake 3.28+、
  Ninja、许可文件和 VC 运行库安装包。在仓库根用 PowerShell 7 执行下面的命令。首次构建需要联网。
  脚本会构建 Development full 和 Shipping game、运行验证并生成开发包。使用新输出目录。
  macOS arm64 尚待实机验证，后续版本取消 Linux 支持，暂缓 Vulkan，平台命令见构建指南。

```powershell
git submodule update --init --recursive
pwsh -File tools/build_windows_engine.ps1
```

### 校验、解压、试启动

在 ZIP 所在目录执行。把第一行换成实际文件名。若来自本地构建，先进入仓库的 `build` 目录。
将散列与可信发布方提供的校验值核对。下面使用同名 `.zip.sha256` 的第一列。

```powershell
$zip = './star-engine-win64-YYYYMMDD-HHMMSS.zip'
$expected = ((Get-Content "$zip.sha256" -First 1) -split '\s+')[0]
if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $expected) { throw 'SHA256 mismatch' }
if (Test-Path ./star-kit) { throw 'Choose a fresh destination' }
Expand-Archive -LiteralPath $zip -DestinationPath ./star-kit
Get-ChildItem ./star-kit -Filter start.cmd -Recurse
```

进入找到的 `start.cmd` 所在目录。确认 `bin`、`starter`、`game-module`、`sdk`、`source`、
`tools`、`dependencies` 和 `licenses` 都在。若系统提示缺少 VC 运行库，运行包内
`tools/vc_redist.x64.exe` 安装或修复，再试一次。不要从其他安装目录拼凑 DLL。

双击 `start.cmd`，或执行下列短时启动检查。启动脚本固定打开原模板并指定 D3D11 Basic。
看到 Hierarchy 中的 `Origin` 即可关闭窗口。该对象只有 Transform，视口没有模型是正常现象。

```powershell
./bin/star-editor.exe --project=./starter/starter.starproject --d3d11 --frames=12
if ($LASTEXITCODE) { throw 'Editor startup failed' }
```

编程用户在上述 x64 开发终端中进入包根目录，每个新会话执行一次以下检查。
第一行开头的点和空格会让环境设置留在当前会话。CMake 和 Ninja 使用包内版本。

```powershell
. ./environment.ps1
Get-Command cl.exe, clang.exe, cmake.exe, ninja.exe
Get-Content ./toolchain.txt
```

升级前备份整个项目，包括源码、项目文件、Content、所有 `.meta` 和需要的 Saved 恢复数据。
用新包打开副本，重新生成模块及 Shipping 构建目录，在副本验证后再切换。移除旧包前先迁出放在包内的项目。

<a id="editor"></a>

## 编辑器工作流

1. 关闭编辑器。复制整个 `starter`，保留场景旁的 `.meta`。选择一个尚不存在的目录名。
2. 用下列命令打开副本。启动日志应包含 `1 objects and 0 diagnostics`。
3. 在 **Hierarchy** 选中 `Origin`，在 **Inspector** 查看 Transform。
   点击 **Create Object** 新建对象。按 Ctrl+Z 撤销，再按 Ctrl+Y 恢复。
4. 按 Ctrl+S 保存当前场景，关闭并用同一命令重开副本。检查层级中有两个对象。
   双击 `start.cmd` 始终打开原模板，继续编辑副本请使用副本路径。
5. 在 **Play** 菜单开始运行，暂停后可用 **Step** 单步。**Stop** 返回编辑场景。
   若要保留模拟中的位姿，停止前对原场景已有的对象使用 **Keep Transform**，然后保存。

```powershell
if (Test-Path ./my-game) { throw 'Choose a fresh project folder' }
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

<a id="samples"></a>

## 示例游戏

在 `samples` 分别解压 `star-platformer.zip` 和 `star-push-boxes.zip`。
进入各自含 EXE 的目录运行，保留同级的 Content、D3D12 和 DLL。
也可直接在引擎根目录运行开发版。

| 游戏 | 操作 | 自动检查 |
| --- | --- | --- |
| Platformer | A/D 或左右方向键移动，空格跳跃，R 重置，Esc 退出 | `./bin/star-platformer.exe --d3d11 --frames=12` |
| Push Boxes | WASD 移动并推动箱子，R 重置，Esc 退出 | `./bin/star-push-boxes.exe --d3d11 --demo --frames=300` |

两个 ZIP 是独立的 Shipping 程序。它们的源码位于包内 `source/samples/platformer` 和 `source/samples/push-boxes`，
不作为编辑器项目打开。开发包里的 `star-game.exe` 需要自己的游戏清单和 Pak，编辑请启动 `star-editor.exe`。

<a id="assets"></a>

## 项目与资产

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

在 1.1 开发版中展开 **Content → Asset tools**，选择带元数据的源文件。**Move / Rename** 使用
相对于 Content 的目标路径，父目录须存在，保留原扩展名。移动前保存场景，启动场景不能直接移动。
**Reimport and preview** 跳过已有导入缓存，显示结果类型、大小及纹理信息。
**Check references before deletion** 检查当前场景、启动设置、AlwaysCook 和 Content 下的 GUID 文本。
路径引用或其他二进制编码的依赖需要另行检查。此操作不会删除文件。

<a id="objects"></a>

## 对象手册

`World` 持有场景和模块，`Scene` 持有对象及组件。`GameObject` 提供名称、身份、层级、位姿和行为回调。
相机、灯、角色和声源均由对象组合组件得到。引擎提供通用对象，项目可注册派生类。
`Origin`、`Spawn` 等只是实例名。两个同名对象可以有不同的 GUID 和组件。

### 从编辑器或场景文件创建

用 **Create Object** 创建普通对象，改名后按 Enter。选中对象，在 **Add Component** 选类型，
悬停确认完整类型名。列表排除已有组件。Ctrl+S 后重开验证。

1.1 开发版可按住 Ctrl 多选。Inspector 显示首个对象的值，修改共享字段后可一次撤销。
在 Hierarchy 右键点击目标行，用 **Duplicate** 复制该对象及其子树，或用 **Delete Object** 删除它。
在 Inspector 右键点击组件标题，用 **Remove Component** 移除组件。Transform 不可移除。
创建、复制、放置模型、实例化预制体和改名时，编辑器在整个场景内区分大小写检查名称。遇到重名时使用第一个空闲编号，例如 `Box`、`Box (1)`、`Box (2)`。旧场景加载时保留原名。
**Parent** 保持世界变换并调整父节点，视口 **Snap** 打开变换吸附。
在 **Field values** 中用 **Reset** 恢复构造默认值。数组按 YAML 输入，GUID 引用用带引号的
32 位十六进制字符串。按 Enter 提交，Ctrl+Enter 换行。对象和资产引用要分别使用目标对象或元数据中的 GUID。
成为 Prefab 实例的根对象可逐字段还原或应用到源文件。应用时当前场景中仍使用原值的实例会一起更新。
嵌套实例随子树保存，Cook 拒绝循环依赖。

需要直接修改场景文件时，
关闭编辑器，备份场景，用 UTF-8 编辑 `.scene`。以下是一份完整的小场景，可在练习副本中替换
`Content/start.scene` 内容，保留原 `.meta`。重开后检查 Camera2D 与 PixelPerfectCamera2D 同在一个对象上。

```yaml
StarFile: Scene
Version: 1
Scene: {Name: Demo}
GameObjects:
  - Guid: "10000000000000000000000000000001"
    Order: 0
    Name: View
    Components:
      - {Type: "star::Transform", position: [0, 0, 5]}
      - {Type: "star::Camera2D", orthographic_height: 10}
      - {Type: "star::PixelPerfectCamera2D", reference_width: 320, reference_height: 180}
```

复制对象条目时用 `[guid]::NewGuid().ToString('N')` 生成新的 32 位十六进制 Guid，更新 Order、Name 和相关引用。
对象级 `Type` 可省略，指定时填已注册的对象类型。`Components` 中每项各有自己的 `Type`。
上例只配置视图，需另加带纹理的精灵才能看到图像。资产 GUID 取自资产的元数据，关节目标取对象 Guid。

### 在 C++ 中管理对象

以下函数接收已有场景，在所有者线程、遍历之外调用。调用者负责处理返回的 `false`。
命令分批生效，后一步失败时，前面已创建的对象仍在。

```cpp
#include "scene/world.hpp"

bool makeLamp(star::Scene &scene) {
    const auto stand = scene.createObject("Stand");
    const auto lamp = scene.createObject("Lamp");
    if (!stand || !lamp) {
        return false;
    }
    auto *object = scene.findObject(*lamp);
    if (!object) {
        return false;
    }
    auto pose = object->getTransform();
    pose.position.y = 2.0F;
    object->setTransform(pose);

    star::Light light;
    light.intensity = 3.0F;
    if (!scene.queueSetParent(*lamp, *stand, false) ||
        !scene.queueAddComponent(*lamp, star::componentTypeId<star::Light>(), &light) ||
        !scene.commitCommands()) {
        return false;
    }
    const auto *result = scene.findComponent<star::Light>(*lamp);
    return result && result->intensity == 3.0F;
}
```

| 任务 | 接口与生效时机 |
| --- | --- |
| 建立世界 | 创建 `star::World world`，检查 `world.createScene()` 的结果，成功后解引用得到 `Scene *`。由 World 释放场景。 |
| 立即创建 | 空闲阶段用 `scene.createObject("Name")`，需要恢复身份时可传 Guid。重复或无效 GUID 会失败。 |
| 延迟创建 | 在遍历中调用 `queueSpawn("Name")`，或用 `queueSpawn<T>("Name")` 创建可默认构造的派生类。模块类型用 `queueSpawn("Name", reflect::makeTypeId("demo::Runner"))`。保留返回的 SpawnToken，提交后 `resolve(token)` 再 `findObject`。 |
| 按名称查找（开发版） | `scene.findObjectByName("Box")` 区分大小写并精确匹配，仅有一个匹配时返回对象指针，未找到或重名时返回 `nullptr`。`scene.findObjectsByName("Box")` 返回全部匹配句柄。两者均线性扫描场景，频繁访问请保存句柄。 |
| 查找和枚举 | `getObjects()` 取句柄，`findObject(handle)` 或 `findObject(guid)` 查对象，检查空指针。`getHandle()` 适合同一场景内跨帧，`getGuid()` 适合保存与重载。`getName()/setName()` 只读写显示名。 |
| 获取环境 | 对象附着后用 `getScene()`、`getWorld()`。构造函数中先设 Tick 选项，访问场景放到生命周期回调。 |
| 改位姿 | 复制 `getTransform()` 的局部值，修改后 `setTransform`。`getWorldTransform().matrix` 读取合成矩阵。要从世界矩阵反推局部值，用 `localTransformForWorld`，检查奇异矩阵或剪切导致的失败。 |
| 调整层级 | `getParent()` 查父对象。`setParent(parent)` 默认保留世界位姿，传 `nullptr` 脱离。批量用 `queueSetParent(child, parent, false)` 保留局部值。禁止环。提交后由 `findHierarchy` 查询父子和兄弟句柄。 |
| 激活 | `setActive(false)` 禁用，恢复时传 true。用 `isActiveInHierarchy()` 检查父链生效后的状态。 |
| 查询组件 | `object->tryGetComponent<T>()` 或 `scene.findComponent<T>(handle)` 可返回空。`getComponentTypes(handle)` 枚举实例类型，`findComponentType(id)` 查元数据。 |
| 增删组件 | `queueAddComponent(handle, componentTypeId<T>(), &value)` 复制初值，省略初值用默认构造。重复添加保留旧值。`queueRemoveComponent(handle, componentTypeId<T>())` 移除可选组件，缺失时无操作。 |
| 销毁 | `object->destroy()` 或 `scene.queueDestroy(handle)`，检查结果和 `isPendingDestroy()`。提交后重新查询，禁止手动 delete。停止运行后用 `world.unloadScene(scene)` 卸载整个场景。 |

遍历回调中只排队，等阶段边界再查结果。在查询中调用 `commitCommands()` 仍会延后。
对象指针只借用，组件地址最多使用到下一次结构提交。场景卸载、模块重载后重新按 GUID 查找。
`std::expected` 失败时可读取 `.error()`，常见错误有 `InvalidHandle`、`Busy`、`RequiredComponent` 和 `HierarchyCycle`。

### 运行与生命周期

自建宿主先检查 `world.beginPlay()`，逐帧调用 `world.tick(delta)`（秒），结束时检查 `world.endPlay()`。
用 `configureFixedStep(step, max_steps)` 设置固定步长和每帧最大步数。编辑器 Play 已负责驱动世界。

| 回调 | 适合的工作 |
| --- | --- |
| `onCreate()` | 对象附着时初始化。读取场景反序列化的组件前仍须判空，后续排队添加的组件可能还不存在。 |
| `onEnable()`、`onDisable()` | 随有效激活状态建立和解除临时订阅。允许多次切换。 |
| `onBeginPlay()` | 开始游戏时初始化本次运行的状态。需要保持编辑数据不变时，在这里初始化运行值。 |
| `onTick(float dt)` | 默认关闭，用 `setTickEnabled(true)` 开启。`setTickGroup` 可选 PrePhysics、PostPhysics、Update、LateUpdate，默认 Update。`addTickPrerequisite(other)` 设前置对象并检查循环依赖。 |
| `onEndPlay(EndPlayReason)` | 根据 WorldStopped、SceneUnloaded、Destroyed 清理本次运行资源。 |
| `onDestroy()` | 做对象最终清理。避免在外部保留指向对象或组件的回调。 |

这些覆写都要用 `noexcept`。大量同类对象可用 `System` 集中遍历，给 `SystemDescriptor` 指定唯一 id、阶段和
`reads`、`writes`，在 `execute(SystemContext &)` 中用 `each<T>`。只读查询使用 `const T`，
未声明访问可能返回 `UndeclaredAccess`。参考包内 `game-module/game_module_fixture.cpp` 的 ScoreSystem。

### 保存与复用

引入 `scene/scene_archive.hpp`。`saveSceneYaml(scene)` 返回文本，`loadSceneYaml(world, text)` 成功后读
`scene` 与 `diagnostics`。检查导入可用 `serialization::LoadPolicy::Strict`。二进制对应
`saveSceneBinary`、`loadSceneBinary`。调用前先加载定义自定义类型的模块。
用 `savePrefabYaml(scene, root)` 保存子树，再调用 `instantiatePrefabYaml(scene, text, prefab_guid)`，
取结果的 `root`。需要改名时传入 `PrefabOverride` 数组，指定源对象 GUID、路径 `Name` 和字符串 ArchiveValue。
普通实例使用新身份。`preserve_guids=true` 用于恢复快照，注意与现有对象的 GUID 冲突。

<a id="components"></a>

## 内置组件使用手册

本节逐项覆盖 `engine/source/runtime/scene/src/builtin_components.cpp` 中注册的 36 种类型。下面省略 `star::` 前缀。
在编辑器中按名称添加，或将配置写入对象的 `Components` 数组。C++ 使用 `scene/components.hpp`，
按[灯光示例](#objects)构造结构体、设置字段、排队并提交。表中字段名可用于查找源码。
用 `scene.getRegisteredComponentTypes()` 查看本场景当前可用类型，其中还可能包括项目模块。

场景文件的字段格式要按类型选。二维向量使用 `{x: 4, y: 0.5}`，三维位置可用 `[0, 3, 0]`。
枚举填名称，例如 `motion: Dynamic`。省略的字段由组件默认值初始化。编辑前备份，保存后检查启动日志中的
diagnostics 数量，再用 Cook 验证。编辑器可以带诊断打开文件，Cook 对格式要求更严格。

[落球练习](tutorials.md#fall)演示了两个对象如何组合四种物理组件。要在 C++ 中替换碰撞形状，
先排队移除旧形状再添加新形状，在下一次物理步之前一起提交，重新查询组件确认结果。

### 空间、相机与二维绘制

| 组件 | 如何使用 | 检查方法 |
| --- | --- | --- |
| `Transform` | 每个对象必备。`position` 为局部 XYZ，`rotation` 用单位四元数，`scale` 默认三轴 1。继承父对象变换。 | 先把局部 X 设为 1，平移父对象，比较局部值与世界矩阵。不可移除。 |
| `Camera` | 透视相机。`vertical_fov` 用弧度，默认 π/3。设置 `0 < near_plane < far_plane`，默认 0.1 到 1000。 | 把模型放在相机前方、裁剪范围内。区分编辑器自由视角与游戏相机。 |
| `Camera2D` | 沿 −Z 看向 XY 平面，以对象位置为中心。`orthographic_height` 是完整视野高度，默认 10，`near_plane/far_plane` 默认 −100 和 100。 | 不挂像素相机时把高度加倍，同一精灵占屏高度应减半。 |
| `PixelPerfectCamera2D` | 与 Camera2D 同挂，覆盖正交高度。`reference_width`、`reference_height` 默认 320×180，`pixels_per_unit` 默认 16。`integer_scaling` 开启整倍放大，关闭可分数缩放。 | 参考视野为 20×11.25 世界单位。使用同一像素密度制作精灵，调整窗口检查边缘。 |
| `SpriteRenderer2D` | `atlas` 填纹理 GUID，`uv_min/uv_max` 选区，`size` 指定世界尺寸，`pivot` 默认中心。使用图集时填图集 GUID 和 `region`，区域矩形、轴心和像素尺寸优先，按 `pixels_per_unit` 换算。 | `tint` 用 RGBA，`flip_x/flip_y` 镜像。先调 `layer` 再调 `order`，同级可开 `sort_by_y` 按底边排序。检查透明度和区域名。 |
| `TilemapRenderer2D` | `tilemap` 填地图资产 GUID，`tile_size` 为每格世界尺寸，默认 1。用 `layer` 和 `sort_by_y` 安排遮挡。 | 地图与图块集应可解析。需要阻挡时另配 TilemapCollider2D，保持尺寸、原点一致。 |

### 三维绘制与动画

| 组件 | 如何使用 | 检查方法 |
| --- | --- | --- |
| `MeshRenderer` | `mesh` 绑定静态模型资产 GUID，按模型槽位填写 `materials` 中的材质 GUID。`cast_shadows` 默认开，`layer_mask` 默认 1。 | 先检查模型、材质和纹理均进入 Cook，再检查相机范围、灯光和渲染路径。 |
| `Light` | `directional=false` 为点光源，放在对象原点，用 `range` 控制范围。设为 true 时按对象局部 −Z 照射。`color` 为 RGB，`intensity` 默认 1。 | 点光源改位置和范围，方向光改旋转。场景内需有能受光的表面。 |
| `Animator` | 设置动画图 `graph` 和匹配的 `skeleton` GUID。`speed` 默认 1，`preview` 控制预览选项。按图的槽位调用 `setFloat`、`setInteger`、`setBool` 或 `trigger`，检查布尔返回值。 | 更新后读 `status()`。Idle 时查配置，MissingAsset 查资产，InvalidAsset 查兼容性，SamplingFailed 查采样。Ready 时读取 `pose()`、`events()` 和 `rootMotion()`，及时消费借用数据。 |
| `SkeletalMeshRenderer` | `mesh` 指向蒙皮模型，配套 Animator 使用相同骨架。按需设置 `cast_shadows` 和 `layer_mask`，默认所有层。 | 先检查姿态非空，再核对骨骼索引、权重和渲染路径。静态网格用 MeshRenderer。 |

添加渲染组件只描述要绘制的数据。自建宿主还要把资产交给 AssetManager、提取渲染快照并提交绘制。
可从 `scene/static_render_snapshot.hpp` 调用 `extractStaticRenderSnapshot`，在动画和变换传播后提取几何与灯光。
直接使用 UV 的精灵和地图用 `scene/sprite_snapshot.hpp` 的 `buildSpriteScene`，
命名图集区域用 `scene/sprite_scene.hpp` 的 `buildAtlasSpriteScene`。
若需计算二维相机视野，包含 `scene/camera_2d.hpp`，调用 `resolveCamera2DView(camera, pixel, width, height)`，
其中 `pixel` 是同对象像素相机指针，没有时传 `nullptr`。
仅有相机、光源或碰撞体时，不能据空白画面判定组件加载失败。

### 物理组合规则

1. 使用启用了物理的构建。刚体必须是根对象，只挂同维度的一个刚体和**恰好一种**同维度碰撞体。
   同一对象不能混用二维、三维刚体。二维只绕 Z 轴旋转。先用单位缩放和正尺寸验证。
2. `motion` 默认 `Static`，用于固定环境。`Kinematic` 用于主动指定运动的物体，`Dynamic` 用于参与动力学模拟的物体。
   角色控制器自带胶囊，单独放在角色对象上。关节挂在第一个刚体上，`connected_body` 写同场景第二个刚体的对象 GUID。
   锚点为创建时的世界坐标。避免自连，确保两个刚体都有效。
3. 进入 Play 并至少推进一个物理步，再在场景所有者线程调用 `setPhysicsVelocity2D/3D` 或
   `applyPhysicsImpulse2D/3D`，传对象句柄和对应维度向量，检查返回值。发生 `InvalidComponent` 时先查组合和尺寸。
   固定步可能需要累计多个短帧。碰撞形状与显示内容分别配置。

<a id="physics2d"></a>

### 二维物理

| 组件 | 设置与用法 |
| --- | --- |
| `RigidBody2D` | 给落体设 `motion=Dynamic`，`density` 控制密度，`linear_damping` 控制线性阻尼，`gravity_scale` 默认 1。`fixed_rotation` 防翻滚，快速运动可开 `continuous`。 |
| `BoxCollider2D` | `half_extents` 是半宽、半高。宽 8 高 1 的平台填 `{x: 4, y: 0.5}`。用局部 `offset` 和 `angle` 调整盒子。 |
| `CircleCollider2D` | 轮子或球用 `radius` 和局部 `offset`。半径 0.5 对应单位直径。 |
| `CapsuleCollider2D` | 用 `half_height`、`radius` 和 `offset` 配竖向胶囊。需要圆滑端部的移动刚体可从 0.5、0.25 开始。 |
| `PolygonCollider2D` | `points` 填 3 至 8 个逆时针凸顶点，如 `[{x: 0, y: 0}, {x: 1, y: 0}, {x: 0, y: 1}]`。局部 `offset`、`angle` 可调。避免凹形和自交。 |
| `EdgeCollider2D` | `points` 两点生成单边，四点及以上可构造单侧链。`loop` 控制闭合。用于静态边界，从两侧测试法向。 |
| `TilemapCollider2D` | 配 Static 刚体。`tilemap` 指向地图，`tile_size` 匹配绘制尺寸，左下角落在对象原点。`one_way` 只在另一物体位于表面上方时解算接触。自建宿主在首次步进前用 `setTilemapDirectory` 指向含 GUID 命名 .tilemap 和图块集的目录。 |
| `CharacterController2D` | 原点在脚底中心。`radius`、`half_height` 控制胶囊，`max_slope_degrees` 限坡，`step_height` 控制跨阶，`stick_distance` 控制贴地。用 `movePhysicsCharacter2D(handle, {3, 0}, 0)` 向右，跳跃时传正跳速。 |
| `DistanceJoint2D` | 填 `first_anchor`、`second_anchor`，用 `min_length` 和 `max_length` 限制距离。两者设成相同正值可测试固定长度。 |
| `RevoluteJoint2D` | 门轴用 `anchor`。开 `enable_limit` 后设 `lower_angle/upper_angle`。开 `enable_motor` 后设 `motor_speed` 和正 `max_motor_torque`，观察旋转。 |
| `PrismaticJoint2D` | 滑台设 `anchor` 和单位 `axis`，如 `{x: 1, y: 0}`。`enable_limit` 配 `lower_translation/upper_translation`，`enable_motor` 配 `motor_speed` 和 `max_motor_force`。 |
| `WeldJoint2D` | 设 `anchor`，把相连两体焊在一起。移动动态端，检查相对角度和相对位置。 |

<a id="physics3d"></a>

### 三维物理

| 组件 | 设置与用法 |
| --- | --- |
| `RigidBody3D` | 动态箱设 `motion=Dynamic`、正 `mass`。`friction` 控制摩擦，`restitution` 控制回弹，`linear_damping` 和 `gravity_scale` 调整运动。快速物体可开 `continuous`，静止后允许休眠用 `allow_sleep`。 |
| `BoxCollider3D` | `half_extents` 按 XYZ 填半尺寸。例如 [5,0.5,5] 做 10×1×10 的地面。 |
| `SphereCollider3D` | `radius` 设正半径。非均匀缩放按最大绝对轴缩放半径，做滚球时优先等比缩放。 |
| `CapsuleCollider3D` | `half_height` 控制中段半高，`radius` 控制半径。沿 Y 轴放置，适合圆头障碍物。 |
| `CylinderCollider3D` | 用 `half_height` 和 `radius` 设置平底圆柱，如半高 1、半径 0.5 的桶。 |
| `ConvexCollider3D` | `model` 指向已烘焙凸包的模型，空 GUID 回退到同对象 MeshRenderer 的模型。可先在 Content 用 Bake Convex Collider。首次步进前用 `setConvexColliderDirectory` 指向 GUID 命名的 SMDL 数据目录。 |
| `MeshCollider3D` | 仅 Static，按三角面构建复杂环境。`model` 可显式指定，留空使用 MeshRenderer 的模型。检查模型数据目录和索引。移动物体改用凸包。 |
| `HeightFieldCollider3D` | 配静态地形。`sample_count` 为偶数 N 且至少 4，`heights` 按行提供 N² 个有限高度。`spacing` 为正的 XZ 采样间距，网格中心对齐对象原点。可先试 4×4 共 16 个值。 |
| `CharacterController3D` | 原点在脚底，`radius`、`half_height` 定胶囊，`mass`、`push_strength` 控制交互，`max_slope_degrees`、`step_height`、`stick_distance` 调整坡道与台阶。用 `movePhysicsCharacter3D(handle, {0, 0, -3}, 0)` 水平前进，跳跃时给正跳速。 |
| `FixedJoint3D` | 指定 `connected_body` 后锁定两体相对姿态。把附件连接到动态主体，检查随动。 |
| `HingeJoint3D` | `anchor` 放到铰链处，`axis` 给单位转轴，竖直门轴用 [0,1,0]。冲量施加后检查绕轴运动。 |
| `DistanceJoint3D` | 分别填写 `first_anchor` 与 `second_anchor`，`min_distance`、`max_distance` 定距离区间，下限不得超过上限。拉开两体检查约束。 |

<a id="audio"></a>

### 声音

| 组件 | 设置与用法 |
| --- | --- |
| `AudioListener` | 在跟随玩家的对象上设置 `enabled=true`。先保留一个启用的监听器，移动它检查空间声音随距离变化。 |
| `AudioSource` | `clip` 填音频资产 GUID。开 `play_on_start` 自动播放，`loop` 循环，`stream` 选择流式读取。`gain` 与 `pitch` 默认 1。`bus` 默认 Sfx，可选 Master、Music、Voice、UI。开 `spatial` 后设置 `min_distance`、`max_distance`，默认 1 和 100。 |

自建宿主把已注册音频资产的 AssetManager 传给 `world.setAssetManager(&manager)`，管理器须比 World 活得久。
检查 `world.enableAudio(star::audio::OutputMode::DefaultDevice)`。场景加载后、第一次 Tick 前调用
`world.preloadAudioClips()`。离线测试可选 `Offline` 并用 `mixAudio` 读样本。
无声时先关空间化，核对 GUID、Cook 登记表、自动播放和增益，再排查距离与设备。

<a id="modules"></a>

## 接入 C++ 游戏模块

自己写类型可按[编程路线](tutorials.md#native)从空目录创建 Steps 组件和 Runner 对象。
也可先用下列现成模块了解加载流程。随包 `game-module` 是独立编译示例，包含 Actor、Score 和模块描述符。在匹配 SDK 的 MSVC x64 开发终端中打开 PowerShell，确认完整 LLVM 的 bin 在 PATH。
在已复制 my-game 的前提下执行以下命令。

```powershell
. ./environment.ps1
cmake -S ./game-module -B ./module-build -G Ninja -DCMAKE_BUILD_TYPE=Development `
    "-DStarEngine_DIR=$PWD/sdk/lib/cmake/StarEngine" "-DSTAR_MODULE_SUFFIX=.dll"
cmake --build ./module-build --target fixture
Copy-Item ./module-build/star-game-module.dll ./my-game/
```

关闭编辑器，在副本的项目文件顶层加入 `Modules: ["star-game-module.dll"]`，重开后检查模块日志。
加载时还会注册 ScoreSystem。要实例化 Actor，把对象级 `Type` 设成 `"game_fixture::Actor"`，
在 Components 中加 `{Type: "game_fixture::Score", value: 5}`。普通运行加载时 onCreate 加 1，
每次 Actor Tick 加 10，LateUpdate 的 ScoreSystem 给每个 Score 加 100。仅给普通对象挂 Score 也会受系统影响。
修改代码后停止 Play，重新构建并更新项目中的 DLL，
使用 **Project → Reload Game Modules**。项目已配置编译命令时也可用 **Build and Reload**。

### 编写自己的模块

1. 在共享头文件用 `struct` 定义可默认构造、可复制且析构不抛异常的组件。为它特化
   `star::ComponentTraits<T>`，给 `name` 赋唯一全限定名。修改字段布局时同步重编模块和使用该头的程序。
2. 用 `reflect::makeProperty` 逐个登记要保存和编辑的成员，再构造 `reflect::TypeInfo`。
   字段的存档名、类型 ID、模块 ID 与版本决定已有数据能否正确恢复。单独的 Scene 可调用
   `registerComponent(type)`，需要让编辑器及多个场景识别时，把元数据指针放进模块描述符的 `components`。
3. 用 `class` 公开派生 `star::GameObject`，在回调里用 `tryGetComponent<T>()` 取数据。
   通过 `makeGameObjectType<T>` 注册可默认构造的类型，把工厂放进 `objects`。组件与对象独立注册。
4. 导出具有 C 链接的 `StarGetModuleDescriptor`，返回长期有效的描述符指针。ABI 使用
   `game_module_abi_version`。可在 `startup` 中用 `GameModuleContext::registerSystem` 注册系统。
   需要清理的模块级资源在 `shutdown` 释放。完整文件见[Runner 示例](tutorials.md#native)。
5. 自建宿主用 `world.loadGameModule(path)` 取得模块 ID，静态宿主用 `registerStaticGameModule`。
   场景加载前完成注册。卸载前保存需要的数据，离开查询与 Tick 后调用 `unloadGameModule(id)` 并检查结果。
   模块对象及其组件可能被移除，重新加载时要重新创建或恢复实例。

自己的 CMake 工程使用 `find_package(StarEngine CONFIG REQUIRED COMPONENTS Scene)` 并链接
`Star::Scene`。跨帧保存对象句柄或 GUID，组件查询返回的指针只在当前有效阶段使用。
遍历时将结构变更入队，卸载前释放旧模块回调和实例。Shipping 还需注册静态模块，见[构建指南](build.md)。

<a id="release"></a>

## Cook、发布和更新

```powershell
./bin/star.exe cook --project ./my-game/starter.starproject --platform windows --config shipping
Get-ChildItem ./my-game/Build/windows/Cooked
```

检查 `asset-registry.yaml`、按 GUID 命名的派生文件和 `Game.pak`。Cook 失败时先看报错中的文件、
字段和 GUID，旧输出可能仍在，请核对退出码。生成可启动 ZIP 时先运行随包的 `./shipping.ps1`，使用包内源码及预编译依赖创建 Shipping 构建目录，
可在 **Project → Build and Package...** 填写绝对路径，或按[构建指南](build.md)使用命令行。

不带自定义模块的完整打包命令见[教程第四课](tutorials.md#shipping)。带自定义模块时保留供 Cook 使用的 DLL，
另按[构建指南](build.md)配置静态目标与描述符入口，并在解压目录运行 `--verify`。
完整项目范例见[发布 Runner](tutorials.md#static)。

发布补丁前保存旧的完整 Pak，重新 Cook 得到新包，再执行
`./bin/star.exe patch ./base.pak ./updated.pak ./001.pak`。将结果放到游戏的
`Content/Patches/001.pak`。启动器先挂载 Game.pak，再按文件名顺序覆盖。删除资产需替换完整包。

<a id="diagnosis"></a>

## 启动诊断

```powershell
./bin/star-editor.exe --project=./starter/starter.starproject --vulkan --frames=12
./bin/star-editor.exe --project=./starter/starter.starproject --d3d11 --frames=60 --screenshot=check.ppm
```

- 1.0 旧版 Windows 默认按 D3D12、Vulkan、D3D11 尝试。显式参数只尝试指定后端。
  从日志中的 `RHI=d3d12 tier=Modern`、`RHI=vulkan tier=Modern` 或 `RHI=d3d11 tier=Basic` 确认实际后端。
  早期 1.0 包若提示 `sampled render targets unavailable`，可显式使用 `--vulkan` 或 `--d3d11`。
  源码版的编辑器和两个原生示例已支持 D3D12 可采样渲染目标。Basic 不提供通用计算着色器。
- 找不到 DLL 或着色器时，先确认完整解压并保留 bin 下的子目录。遇到多窗口问题可加 `--single-window`。
  需要图形验证时另装 Vulkan 验证层，再加 `--validation`。
- 若项目打不开，先用原模板排除环境问题，再检查 YAML、启动场景和模块架构。
  以命令行启动可保留退出前日志。分享问题时附上命令、退出码、实际 RHI、显卡和场景诊断。

<a id="types"></a>

## 公共类和结构体索引

按模块列出 `engine/source` 各模块 `include` 下定义的公共类和结构体，包含模板和公开嵌套类型。
同名类型按命名空间区分。仅前置声明的类型、枚举、别名、私有实现、测试和第三方库不在表内。
表头给出包含路径，使用前确认当前构建开启了对应模块。编辑器和资产管线类型适用于工具侧。
在页面内搜索类名即可定位职责，再打开对应头文件查看完整签名。

[场景与对象](#api-scene) · [基础设施](#api-core) · [平台](#api-platform) · [输入](#api-input) · [作业](#api-jobs) · [反射](#api-reflection) · [序列化](#api-serialization) · [运行时资产](#api-asset) · [资产管线](#api-asset-pipeline) · [动画](#api-animation) · [音频](#api-audio) · [物理](#api-physics) · [渲染](#api-renderer) · [图形硬件接口](#api-rhi) · [游戏界面](#api-ui) · [编辑器核心](#api-editor) · [编辑器界面](#api-editor-ui)

<a id="api-scene"></a>

### 场景与对象（scene）

`scene/components.hpp` · `star`

36 种组件见[内置组件使用手册](#components)。其余类型如下。

| 类型 | 作用 |
| --- | --- |
| `WorldTransform` | 保存场景计算的世界矩阵，用 findWorldTransform 查询 |
| `Hierarchy` | 记录父子、兄弟、深度与顺序，用 findHierarchy 查询 |
| `ComponentTraits` | 提供组件全限定名，供 componentTypeId 计算类型标识 |

`scene/game_module.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `GameObjectType` | 绑定派生对象名、ID 和工厂 |
| `GameModuleContext` | 供模块启动时注册系统 |
| `GameModuleDescriptor` | 声明 ABI、模块身份、组件、对象和启停回调 |

`scene/game_object.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `ObjectHandle` | 场景内带代际的对象引用 |
| `GameObject` | 提供对象身份、层级、位姿和生命周期回调 |

`scene/scene.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SpawnToken` | 跟踪尚未提交的生成请求 |
| `Scene` | 管理对象、组件查询和结构命令 |

`scene/scene_archive.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `LoadedScene` | 返回加载的场景和诊断 |
| `PrefabOverride` | 指定实例化时覆盖的属性 |
| `PrefabInstance` | 返回实例根对象和诊断 |

`scene/sprite_scene.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SpriteSceneError` | 定位精灵提取失败 |
| `SpriteAtlasBinding` | 把图集页关联到渲染纹理 |

`scene/sprite_snapshot.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SpriteSceneEntry` | 关联纹理与世界空间精灵 |
| `SpriteScene` | 保存精灵和地图的绘制快照 |

`scene/static_render_snapshot.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `StaticRenderError` | 定位静态渲染提取失败的对象和模型 |

`scene/system.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SystemDescriptor` | 声明阶段、读写集和依赖 |
| `System` | 实现一批对象的更新行为 |
| `SystemContext` | 在声明的权限内查询和更新组件 |

`scene/world.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `World` | 管理场景、模块、系统、模拟和音频 |

<a id="api-core"></a>

### 基础设施（core）

`core/config.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `ConfigLoadError` | 定位配置读取失败 |
| `ConfigFiles` | 指定配置文件集合 |
| `Config` | 加载并查询配置项 |

`core/containers.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SmallVector` | 少量元素使用内联存储 |
| `FlatMap` | 有序连续键值容器 |
| `FlatSet` | 有序连续集合 |
| `RingBuffer` | 固定容量循环缓冲 |

`core/cvar.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `CVarInfo` | 描述控制台变量 |
| `CVarAssignment` | 表示待应用的变量赋值 |
| `CVarRegistry` | 集中注册与查找变量 |
| `CVar` | 提供类型化变量读写 |

`core/delegate.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `DelegateHandle` | 标识回调订阅 |
| `Delegate` | 绑定单个可调用对象 |
| `MulticastDelegate` | 向多个订阅者广播 |

`core/global_allocator.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `GlobalAllocator` | 提供通用内存分配与释放 |

`core/guid.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `Guid` | 为资产或对象提供稳定标识 |

`core/linear_allocator.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `LinearAllocator` | 顺序分配并整体回收临时内存 |

`core/log.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `LogCategory` | 标识日志类别 |
| `log::LogRecord` | 承载一条日志的内容与上下文 |

`core/math.hpp` · `star::math`

| 类型 | 作用 |
| --- | --- |
| `Vector2` | 二维向量计算 |
| `Vector3` | 三维向量计算 |
| `Quaternion` | 表示和组合旋转 |
| `Matrix4` | 用四阶矩阵变换点与方向 |
| `Matrix4::Vector4` | 表示矩阵列和齐次向量 |

`core/name.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `Name` | 提供可比较的名称标识 |

`core/pool_allocator.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `PoolAllocator` | 在固定存储池中构造和释放对象 |
| `PoolAllocator::Storage` | 提供池分配器使用的存储 |

`core/slot_map.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SlotMap` | 以代际句柄管理可复用槽位 |
| `SlotMap::Handle` | 用索引和代际定位槽位 |

`core/spsc_queue.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SPSCQueue` | 在单生产者和单消费者间传递数据 |

`core/stack_allocator.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `StackAllocator` | 按栈顺序分配并回退内存 |
| `StackAllocator::Marker` | 记录可回退的栈位置 |

`core/tracked_allocator.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `AllocationStats` | 汇总分配统计 |
| `TrackedAllocator` | 跟踪内存分配与释放 |

<a id="api-platform"></a>

### 平台（platform）

`platform/clock.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `FrameClock` | 测量帧间隔 |

`platform/dynamic_library.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `DynamicLibraryError` | 说明动态库加载或符号查找失败 |
| `DynamicLibrary` | 管理动态库及导出符号 |

`platform/mapped_file.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `MappedFile` | 映射文件并管理映射生命周期 |

`platform/platform.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `PlatformContext` | 管理平台子系统生命周期 |

`platform/window.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `PlatformError` | 报告平台操作错误 |
| `WindowEvent` | 携带窗口事件 |
| `WindowDescriptor` | 配置窗口创建参数 |
| `Window` | 管理原生窗口及事件 |

<a id="api-input"></a>

### 输入（input）

`input/input_actions.hpp` · `star::input`

| 类型 | 作用 |
| --- | --- |
| `BindingOverride` | 覆盖默认输入绑定 |
| `InputActions` | 管理输入动作配置 |

`input/player_input.hpp` · `star::input`

| 类型 | 作用 |
| --- | --- |
| `Control` | 标识设备上的输入控件 |
| `Binding` | 把控件映射到动作 |
| `ActionModifiers` | 设置动作值处理参数 |
| `Action` | 定义逻辑动作 |
| `ActionMap` | 按上下文组合动作 |
| `ActionState` | 提供求值后的动作状态 |
| `PlayerInput` | 接收玩家输入并更新动作 |

<a id="api-jobs"></a>

### 作业（jobs）

`jobs/external_tasks.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `ExternalTasks` | 将外部回调交给作业系统并等待完成 |

`jobs/jobs.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `JobHandle` | 标识提交的作业 |
| `Jobs` | 调度作业并等待完成 |

`jobs/task_graph.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `TaskGraph` | 表达任务依赖并组织执行 |
| `TaskGraph::TaskId` | 标识任务图中的节点 |

<a id="api-reflection"></a>

### 反射（reflection）

`reflection/reflection.hpp` · `star::reflect`

| 类型 | 作用 |
| --- | --- |
| `PropertyInfo` | 描述字段及其访问方式 |
| `ContainerOps` | 提供容器访问操作 |
| `TypeOps` | 提供构造、复制和销毁操作 |
| `EnumEntry` | 记录枚举名和值 |
| `EnumOps` | 提供枚举操作 |
| `FunctionInfo` | 描述可反射函数 |
| `BaseAccess` | 提供基类访问 |
| `TypeInfo` | 汇总类型身份、版本、属性和操作 |
| `RegistryError` | 报告注册冲突或元数据错误 |
| `TypeRegistry` | 按模块管理反射类型 |

<a id="api-serialization"></a>

### 序列化（serialization）

`serialization/archive.hpp` · `star::serialization`

| 类型 | 作用 |
| --- | --- |
| `PlainScalar` | 保存未加引号的标量 |
| `ArchiveValue` | 表示归档值 |
| `ArchiveDocument` | 组织归档文档 |
| `ArchiveError` | 定位序列化失败 |
| `LoadResult` | 汇总加载结果 |
| `Archive` | 连接反射数据与归档读写 |

<a id="api-asset"></a>

### 运行时资产（asset）

`asset/asset_manager.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `AssetBlobHandle` | 保有原始字节及加载状态 |
| `AssetHandle` | 保有已解码的类型化资产 |
| `AssetManager` | 注册来源、加载并管理资产生命周期 |
| `AssetRef` | 通过稳定身份引用指定类型的资产 |

`asset/audio_clip_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `AudioClipAsset` | 保存可供音频系统使用的片段 |

`asset/material.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `MaterialRenderState` | 描述材质绘制状态 |
| `MaterialVariantKey` | 标识材质变体 |
| `MaterialAsset` | 定义基础材质 |
| `ResolvedMaterial` | 给出解析后的材质参数 |
| `MaterialInstanceAsset` | 记录基于原材质的实例覆盖 |

`asset/model_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `StaticMeshVertex` | 保存静态网格单个顶点 |
| `StaticPbrMaterial` | 保存模型的 PBR 材质参数 |
| `StaticMeshPart` | 划分网格绘制区段 |
| `StaticModelAsset` | 汇集静态模型几何与材质 |

`asset/pak.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `PakInputAsset` | 描述打包输入 |
| `PakAssetInfo` | 给出包内资产信息 |
| `PakGameVersion` | 表示包对应的游戏版本 |
| `PakArchive` | 打开并读取单个 Pak |
| `PakMounts` | 按挂载次序解析多个包 |

`asset/shader_variants.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `ShaderBinary` | 保存编译后的着色器数据 |

`asset/skinned_model.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SkinJoint` | 记录蒙皮关节 |
| `SkinWeights` | 记录顶点的骨骼影响权重 |
| `SkinnedModelAsset` | 保存可蒙皮网格 |

`asset/sprite_atlas_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SpriteAtlasPage` | 描述图集的一页 |
| `SpriteRegion` | 定义页内区域与轴心 |
| `SpriteAtlasAsset` | 组织图集页和命名区域 |

`asset/texture_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `TextureMip` | 保存一级纹理数据 |
| `TextureAsset` | 组织纹理格式、尺寸与各级数据 |

`asset/tilemap_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `TileAssetEntry` | 描述单个图块 |
| `TilesetAsset` | 组织可用图块集合 |
| `TilemapLayerAsset` | 存储地图单层格子 |
| `TilemapAsset` | 组织地图及图层 |

<a id="api-asset-pipeline"></a>

### 资产管线（asset-pipeline）

`asset-pipeline/asset_database.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `SubAsset` | 子资产标识与描述 |
| `AssetMeta` | 保存源资产身份和导入信息 |
| `AssetDatabaseError` | 报告扫描或元数据问题 |
| `AssetLocation` | 定位源文件与子资产 |
| `AssetDatabase` | 扫描项目并按 GUID 查询资产 |

`asset-pipeline/audio_importer.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `AudioImportError` | 报告音频解码失败 |

`asset-pipeline/cached_audio_import.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `CachedAudioError` | 定位音频缓存失败 |
| `CachedAudioClip` | 携带缓存的音频片段 |

`asset-pipeline/cached_model_import.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `CachedModel` | 保存模型导入缓存结果 |

`asset-pipeline/cached_sprite_atlas_import.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `CachedSpriteAtlasError` | 报告图集缓存问题 |
| `CachedSpriteAtlas` | 携带图集缓存结果 |

`asset-pipeline/cached_texture_import.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `CachedTextureError` | 报告纹理缓存问题 |
| `CachedTexture` | 携带纹理缓存结果 |

`asset-pipeline/convex_decomposition.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `ConvexMeshView` | 借用待分解的几何数据 |
| `ConvexHullMesh` | 保存一个凸包的几何 |
| `ConvexDecompositionSettings` | 设置分解参数 |
| `ConvexDecompositionError` | 说明分解失败原因 |
| `ConvexDecompositionResult` | 汇总生成的凸包 |
| `ConvexDecompositionBackend` | 对接凸分解实现 |

`asset-pipeline/cook_plan.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `CookReference` | 描述 Cook 依赖引用 |
| `CookPlanError` | 定位依赖解析失败 |
| `CookAsset` | 表示计划中的一项资产 |
| `CookPlan` | 汇总需要处理的资产与依赖 |

`asset-pipeline/derived_data_cache.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `DerivedDataError` | 报告派生数据读写失败 |
| `DerivedDataCache` | 按键存取可复用的导入结果 |

`asset-pipeline/model_importer.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `ModelImportError` | 报告源模型解析或转换失败 |

`asset-pipeline/skeletal_cook.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `JointTransform` | 保存关节局部位姿 |
| `SourceJoint` | 描述源骨骼节点 |
| `JointKey` | 记录带时间的关键值 |
| `SourceJointTrack` | 按关节组织关键帧 |
| `SourceAnimation` | 保存待转换动画 |
| `CookedSkeletalAnimation` | 携带烘焙后的骨骼动画数据 |

`asset-pipeline/skinned_model_importer.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `ImportedSkinnedModel` | 汇总蒙皮模型导入结果 |

`asset-pipeline/sprite_atlas_importer.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `SpriteAtlasImportError` | 报告图集导入失败 |

`asset-pipeline/texture_compress.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `BlockCompressedTexture` | 存储块压缩纹理结果 |

`asset-pipeline/texture_importer.hpp` · `star::asset_pipeline`

| 类型 | 作用 |
| --- | --- |
| `TextureImportSettings` | 指定纹理导入参数 |
| `TextureImportError` | 报告图像解码或转换错误 |

<a id="api-animation"></a>

### 动画（animation）

`animation/animation_graph.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `AnimationTrigger` | 表示一次性触发参数 |
| `AnimationCondition` | 比较动画参数 |
| `AnimationTransition` | 定义状态间切换和混合时间 |
| `AnimationGraph` | 组织状态、参数及过渡 |
| `AnimationStateSample` | 表示当前状态采样信息 |
| `AnimationGraphPlayer` | 推进状态并求取过渡 |
| `BlendSample` | 描述混合样本 |
| `BlendWeights` | 给出混合样本权重 |
| `AnimationEvent` | 记录动画时间线事件 |

`animation/animation_graph_asset.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `AnimationBlendSpaceAsset` | 存储混合空间 |
| `AnimationLayerAsset` | 存储动画层 |
| `AnimationStateAsset` | 存储动画状态配置 |
| `AnimationGraphAsset` | 持久化动画图及关联数据 |

`animation/skeletal_animation.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `Skeleton` | 持有骨架数据 |
| `AnimationClip` | 持有可采样动画片段 |
| `SkeletalLayer` | 描述骨骼混合层 |
| `TwoBoneConstraint` | 设置两段骨骼的逆运动学约束 |
| `SkeletalPlayer` | 采样动画并生成骨骼姿态 |

`animation/sprite_animation.hpp` · `star`

| 类型 | 作用 |
| --- | --- |
| `SpriteAnimationFrame` | 描述精灵单帧 |
| `SpriteAnimation` | 组织精灵帧序列 |
| `SpriteAnimationStep` | 返回一次播放推进结果 |
| `SpriteAnimator` | 控制精灵逐帧播放 |

<a id="api-audio"></a>

### 音频（audio）

`audio/audio_engine.hpp` · `star::audio`

| 类型 | 作用 |
| --- | --- |
| `VoiceSettings` | 配置单路播放参数 |
| `AudioEngine` | 管理音频播放与混音 |

<a id="api-physics"></a>

### 物理（physics）

`physics/physics_scene_2d.hpp` · `star::physics2d`

| 类型 | 作用 |
| --- | --- |
| `BoxCollider` | 矩形形状 |
| `CircleCollider` | 圆形形状 |
| `CapsuleCollider` | 胶囊形状 |
| `PolygonCollider` | 凸多边形形状 |
| `ChainCollider` | 折线链形状 |
| `ContourCollider` | 轮廓集合形状 |
| `BodyDescriptor` | 配置刚体创建参数 |
| `BodyState` | 读取刚体运动状态 |
| `ContactEvent` | 报告接触变化 |
| `RayHit` | 提供射线命中信息 |
| `DistanceJoint` | 限制间距 |
| `RevoluteJoint` | 绕点转动 |
| `PrismaticJoint` | 沿轴滑动 |
| `WeldJoint` | 焊接两体 |
| `JointDescriptor` | 组合关节目标和约束 |
| `CharacterDescriptor` | 配置角色胶囊与移动参数 |
| `CharacterState` | 读取角色运动与接地状态 |
| `PhysicsScene` | 管理二维物理世界和步进 |

`physics/physics_scene_3d.hpp` · `star::physics3d`

| 类型 | 作用 |
| --- | --- |
| `BoxCollider` | 盒形形状 |
| `SphereCollider` | 球形形状 |
| `CapsuleCollider` | 胶囊形状 |
| `CylinderCollider` | 圆柱形状 |
| `ConvexHullCollider` | 单个凸包 |
| `CompoundConvexCollider` | 组合多个凸包 |
| `MeshCollider` | 三角网格形状 |
| `HeightFieldCollider` | 高度采样地形 |
| `BodyDescriptor` | 配置刚体创建参数 |
| `BodyState` | 读取刚体运动状态 |
| `ContactEvent` | 报告接触变化 |
| `RayHit` | 提供射线命中信息 |
| `CharacterDescriptor` | 配置角色控制器 |
| `CharacterState` | 读取角色运动与接地状态 |
| `FixedJoint` | 锁定相对姿态 |
| `DistanceJoint` | 限制间距 |
| `HingeJoint` | 绕轴转动 |
| `JointDescriptor` | 组合关节目标和约束 |
| `PhysicsScene` | 管理三维物理世界和步进 |

<a id="api-renderer"></a>

### 渲染（renderer）

`renderer/forward_renderer.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `ForwardRenderError` | 说明前向渲染失败 |
| `ForwardMaterial` | 组织前向绘制材质 |
| `ForwardRenderOptions` | 配置渲染选项 |
| `ForwardImage` | 保存输出图像 |
| `ForwardRenderer` | 执行前向绘制 |

`renderer/pixel_perfect_camera.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `PixelPerfectSettings` | 配置参考分辨率和像素密度 |
| `Camera2DView` | 保存算出的二维视图 |

`renderer/render_scene.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `RenderCamera` | 描述相机矩阵和投影 |
| `RenderDirectionalLight` | 给出方向光数据 |
| `RenderPointLight` | 给出点光源数据 |
| `RenderBounds` | 给出几何包围范围 |
| `RenderScene` | 保存供渲染器消费的场景数据 |

`renderer/sprite_atlas.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `SpritePlacement` | 表示精灵在图集中的放置结果 |

`renderer/sprite_mesh.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `PixelRect` | 像素坐标矩形 |
| `UvRect` | 纹理坐标矩形 |
| `SpriteStyle` | 定义精灵绘制样式 |
| `Sprite` | 描述一个待绘精灵 |
| `SpriteVertex` | 保存精灵顶点数据 |
| `SpriteDraw` | 描述一次精灵绘制 |
| `SpriteMesh` | 汇集顶点、索引和绘制批次 |

`renderer/sprite_renderer.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `SpriteGeometry` | 组织精灵几何输入 |
| `SpriteView` | 描述精灵视图 |
| `SpriteRenderer` | 提交精灵绘制 |

`renderer/tile_map.hpp` · `star::renderer`

| 类型 | 作用 |
| --- | --- |
| `TileDefinition` | 定义可绘制图块 |
| `TileMapDescriptor` | 指定地图配置 |
| `TileMap` | 管理图块和分块几何 |

<a id="api-rhi"></a>

### 图形硬件接口（rhi）

`rhi/render_graph.hpp` · `star::rhi`

| 类型 | 作用 |
| --- | --- |
| `RenderTextureHandle` | 标识图中纹理 |
| `RenderPassHandle` | 标识绘制阶段 |
| `RenderTextureDesc` | 声明图纹理参数 |
| `RenderResourceUse` | 声明阶段的资源访问 |
| `RenderPassDesc` | 定义绘制阶段 |
| `RenderBarrier` | 描述访问同步屏障 |
| `RenderResourceLifetime` | 记录资源存活区间 |
| `RenderTransientTexture` | 描述临时纹理 |
| `RenderTextureReuse` | 记录纹理复用关系 |
| `CompiledRenderGraph` | 保存编译后的执行计划 |
| `RenderGraph` | 构建并编译渲染依赖图 |

`rhi/rhi.hpp` · `star::rhi`

| 类型 | 作用 |
| --- | --- |
| `Handle` | 为不同资源提供类型安全句柄 |
| `BufferDesc` | 声明缓冲区 |
| `TextureDesc` | 声明纹理 |
| `Capabilities` | 报告后端能力 |
| `DeviceCreateInfo` | 指定创建设备选项 |
| `SubmitToken` | 标识一次提交 |
| `SyncPoint` | 指定同步点 |
| `BufferBarrier` | 描述缓冲区访问转换 |
| `TextureBarrier` | 描述纹理访问转换 |
| `ShaderModuleDesc` | 指定着色器模块 |
| `SamplerDesc` | 配置纹理采样 |
| `TextureViewDesc` | 选择纹理视图范围 |
| `BindGroupLayoutEntry` | 声明单个绑定槽 |
| `BindGroupLayoutDesc` | 汇总绑定组布局 |
| `PipelineLayoutDesc` | 声明管线资源布局 |
| `ComputePipelineDesc` | 配置计算管线 |
| `DrawIndirectArguments` | 保存间接绘制参数 |
| `BindGroupEntry` | 指定单个实际绑定 |
| `BindGroupDesc` | 组合绑定资源 |
| `VertexAttribute` | 声明顶点属性 |
| `VertexBufferLayout` | 描述顶点缓冲布局 |
| `GraphicsPipelineDesc` | 配置图形管线 |
| `RenderPassBeginInfo` | 指定开始绘制时的附件等信息 |
| `SwapchainDesc` | 配置交换链 |
| `SwapchainInfo` | 返回实际交换链信息 |
| `CommandList` | 记录绘制、计算和拷贝命令 |
| `Device` | 创建资源、提交命令并管理同步 |

`rhi/shader_compiler.hpp` · `star::rhi`

| 类型 | 作用 |
| --- | --- |
| `ShaderCompileOptions` | 指定着色器编译参数 |
| `SpirvModule` | 保存 SPIR-V 编译结果 |

`rhi/vulkan.hpp` · `star::rhi`

| 类型 | 作用 |
| --- | --- |
| `VulkanProbeOptions` | 设置 Vulkan 探测选项 |
| `VulkanProbeInfo` | 汇总探测结果 |
| `VulkanDeviceInfo` | 描述 Vulkan 设备 |
| `VulkanContext` | 管理 Vulkan 上下文 |

<a id="api-ui"></a>

### 游戏界面（ui）

`ui/ui_document.hpp` · `star::ui`

| 类型 | 作用 |
| --- | --- |
| `Dimension` | 表示布局尺寸 |
| `Style` | 设置元素样式 |
| `StyleRule` | 把样式应用到匹配元素 |
| `Element` | 描述界面元素 |
| `Rect` | 表示界面矩形 |
| `Event` | 传递界面事件 |
| `NodeView` | 读取节点视图 |
| `UIDocument` | 管理界面树、布局和事件 |

`ui/ui_text.hpp` · `star::ui`

| 类型 | 作用 |
| --- | --- |
| `StringTable` | 按键查找本地化文本 |
| `ShapedGlyph` | 存储排版后的字形 |
| `ShapedText` | 汇集排版结果 |
| `FontAtlas` | 管理字体图集 |
| `DrawQuad` | 描述绘制四边形 |

<a id="api-editor"></a>

### 编辑器核心（editor）

`editor/command.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `EditorCommand` | 可执行和撤销的编辑操作基类 |
| `PropertySlot` | 定位待编辑属性 |
| `CreateObjectCommand` | 创建场景对象 |
| `DeleteObjectCommand` | 删除对象并支持恢复 |
| `RenameObjectCommand` | 记录对象改名 |
| `AddComponentCommand` | 添加组件并支持撤销 |
| `SetPropertyCommand` | 提交一次属性修改 |
| `SetTransformCommand` | 提交一次位姿修改 |

`editor/document.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `EditorError` | 携带编辑操作诊断 |
| `EditorDocument` | 管理编辑场景、选择与命令历史 |

`editor/project.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `ProjectSettings` | 记录项目设置 |
| `EditorProject` | 打开项目并管理项目路径和配置 |

`editor/project_cook.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `CookedAsset` | 描述单项 Cook 输出 |
| `CookedProject` | 汇总项目 Cook 产物 |

`editor/sprite_atlas_editor.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `AtlasEditError` | 报告图集编辑问题 |
| `SpriteAtlasEditorModel` | 编辑图集区域及相关数据 |

`editor/texture_preview.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `TexturePreviewInfo` | 提供纹理预览所需信息 |

<a id="api-editor-ui"></a>

### 编辑器界面（editor-ui）

`editor-ui/editor_shell.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `EditorShellStatus` | 将宿主状态传给面板 |
| `PanelUi` | 为扩展面板提供绘制控件 |
| `EditorShell` | 组织面板、布局和编辑器交互 |

`editor-ui/imgui_layer.hpp` · `star::editor`

| 类型 | 作用 |
| --- | --- |
| `UiError` | 报告界面初始化或绘制失败 |
| `ImGuiLayerOptions` | 配置 ImGui 集成 |
| `ImGuiLayer` | 管理 ImGui 帧与渲染接入 |
