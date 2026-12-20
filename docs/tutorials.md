# Star Engine 1.0 入门教程

先按[安装与首次启动](engine-guide.md#install)准备环境。选择一条练习路线，项目目录彼此独立。

- [编辑与发布](#course)用 `course` 做场景，练习保存、预览、Cook 和打包。
- [物理实验](#fall)用 `fall-game` 配置刚体和碰撞体，观察落球。
- [1.1 开发版快速入门](#native-template)用模板创建独立 C++ 项目，添加类型并验证编译失败恢复。
- [C++ 开发](#native)用 `runner-game` 自定义组件、对象和模块，运行一帧并验证数值，最后[发布带模块的游戏](#static)。

<a id="course"></a>

## 编辑与发布路线

用 Windows x64 开发包制作一个有两个定位点的场景，观察预览如何隔离修改，再把同一场景做成可验证的游戏包。
定位点没有可见模型，本练习通过对象名称、坐标和资产登记表验收。想体验带画面和操作的游戏，
见[手册中的两款示例](engine-guide.md#samples)。

完整解压开发包，用 PowerShell 进入能看到 `start.cmd` 的目录。前三课使用随包工具。
第四课还需匹配的 MSVC x64、Windows SDK 和 LLVM，详见[构建指南](build.md)。
按顺序操作，保留模板原件。重复练习时请换一个新的工作目录名并同步修改后面的路径。

### 第一课　建立出生点和终点

```powershell
if (Test-Path ./course) { throw 'Choose a new project folder' }
Copy-Item ./starter ./course -Recurse
./bin/star-editor.exe --project=./course/starter.starproject --d3d11
```

1. 在 **Hierarchy** 选中 `Origin`，在 **Inspector → Object Name** 输入 `Spawn` 并按 Enter。
   保留原点坐标。把鼠标放到 **Object ID** 上，记下这个对象的 GUID。
2. 点击 **Create Object**，选中新对象，同样改名为 `Goal`。在 **Transform** 中将位置的 X 改为 5，
   Y 和 Z 保持 0。单击 x 输入框，按 Ctrl+A 选中旧值，输入 5，按 Enter 确认。
3. 选中 Spawn，在 **Add Component** 选择 Camera2D。在 **Components** 展开它，
   查看 `orthographic_height` 默认值 10。再次打开添加列表，确认该类型已不在可选项中。
   再添加 PixelPerfectCamera2D，核对默认参考分辨率为 320×180。两者配合提供像素对齐的视图。
4. 按 Ctrl+S，关闭编辑器。只重跑上面最后一行。确认两个名字都在，`Goal` 的 X 仍为 5。
   若只看到 `Origin`，检查命令中的目录。双击 `start.cmd` 会打开模板。

### 第二课　选择要保留的预览修改

1. 启动 **Play** 并暂停，选中 `Goal`，将位置 X 改为 8。点击 **Stop**，重新选择 `Goal`。
   现在 X 应回到 5，因为刚才编辑的是运行副本。
2. 再次运行并暂停，把 `Goal` 的 X 改为 8。这次先在 **Inspector** 点击 **Keep Transform**，
   再停止。确认 X 为 8。按 Ctrl+Z 检查它回到 5，再按 Ctrl+Y 恢复到 8。
3. 按 Ctrl+S 并关闭编辑器。在 PowerShell 中查看保存结果。

```powershell
Get-Content ./course/Content/start.scene
Get-Content ./course/Content/start.scene.meta
```

在场景中找到 `Spawn` 和 `Goal`。前者的 GUID 应与第一课记录的一致。
在 Spawn 的 Components 下搜索 `star::Camera2D` 和 `star::PixelPerfectCamera2D`。
即使默认属性被省略，组件类型仍应保留。
旁边的 `.meta` 标识整份场景资产。下一课用的是这个资产 GUID。

### 第三课　追踪场景如何进入游戏包

```powershell
./bin/star.exe cook --project ./course/starter.starproject --platform windows --config shipping
if ($LASTEXITCODE) { throw 'Cook failed' }
$cooked = './course/Build/windows/Cooked'
Get-Content "$cooked/asset-registry.yaml"
Get-ChildItem $cooked
```

对照 `start.scene.meta`，在登记表的 `Assets` 下找到同一 GUID。模板对应
`9a4bdf5d5a314f16aeab8e56838dc36d`。核对类型为 `Scene`、`File` 指向存在的 .bin，并确认目录里有 `Game.pak`。
两个对象同属一个场景，因此本课只会 Cook 一份场景资产。若登记表里找不到它，先核对
`starter.starproject` 的 `StartupScene` 和场景旁的元数据。命令失败时不要用上次留下的文件判断成功。

<a id="shipping"></a>

### 第四课　验证独立的 Shipping 游戏

在 x64 MSVC 开发终端中启动 PowerShell，回到同一开发包根目录。
使用前三课的项目，不要再次复制 starter。保持项目名 `Starter`，暂不添加自定义模块。

```powershell
. ./environment.ps1
$ship = "$PWD/course-shipping"
./shipping.ps1 -Build $ship
$licenses = (Get-ChildItem ./licenses/*.txt | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
./bin/star.exe package --project "$PWD/course/starter.starproject" --platform windows --config shipping `
    --build-dir $ship --output "$PWD/course-release" --vc-redist "$PWD/tools/vc_redist.x64.exe" `
    --license-files $licenses
if ($LASTEXITCODE) { throw 'Package failed' }
Expand-Archive ./course-release/Starter.zip ./course-unpacked
./course-unpacked/Starter/Starter.exe --verify
if ($LASTEXITCODE) { throw 'Game verification failed' }
```

最后一条检查通过，说明解压出的程序通过了自身的验证。目录名 `course` 只改变了项目路径，
压缩包和程序仍用项目名 `Starter`。再次发布时换用新的输出和解压目录，避免混入旧版本。
图形和交互仍需在目标机器实际运行检查。

| 在哪一步出错 | 先做什么 |
| --- | --- |
| 新项目只有 Origin | 核对 `--project` 指向 course，确认保存的是场景，重开后清空 Hierarchy 搜索。 |
| Stop 后 X 变回 5 | 先选中运行副本里的 Goal，点击 Keep Transform 再停止，最后在编辑场景中保存。 |
| Cook 报缺少资产 | 按错误里的 GUID 对照源文件及 .meta，检查启动场景相对路径，重新 Cook 后再看输出。 |
| 生成器或编译器不匹配 | 在 x64 开发终端重新加载 environment.ps1，核对 toolchain.txt，换新的构建目录。 |
| package 拒绝输出 | 检查当前输出目录是否已有同名 ZIP，换新目录并同步修改解压命令。 |

<a id="fall"></a>

## 物理实验　让球落在平台上

在完整 Windows 开发包根目录另开一个副本。本课无需编译器。用文本文件同时配置两个对象，
再用 Inspector 检查和调整组件。

```powershell
if (Test-Path ./fall-game) { throw 'Choose a fresh directory' }
Copy-Item ./starter ./fall-game -Recurse
```

保留 `start.scene.meta`，用下面的文本替换 `fall-game/Content/start.scene`。

```yaml
StarFile: Scene
Version: 1
Scene: {Name: Drop}
GameObjects:
  - Guid: "00000000000000000000000000001201"
    Order: 0
    Name: Floor
    Components:
      - {Type: "star::Transform", position: [0, -0.5, 0]}
      - {Type: "star::RigidBody2D", motion: Static}
      - {Type: "star::BoxCollider2D", half_extents: {x: 4, y: 0.5}}
  - Guid: "00000000000000000000000000001202"
    Order: 1
    Name: Ball
    Components:
      - {Type: "star::Transform", position: [0, 3, 0]}
      - {Type: "star::RigidBody2D", motion: Dynamic}
      - {Type: "star::CircleCollider2D", radius: 0.5}
```

```powershell
./bin/star-editor.exe --project=./fall-game/starter.starproject --d3d11
```

1. 在 Hierarchy 选中 Ball，确认 Transform 的 Y 是 3。展开组件，比较两个对象的 motion。
   Floor 中心高度 −0.5 加上半高 0.5，顶面正好在 0。
2. 开始 Play，等待约两秒后暂停。重新选中 Ball，看 Inspector 的 Y 值。球应停在约 0.5，
   物理解算允许小误差。这里没有添加绘制组件，请用数值判断。
3. Stop 后初始 Y 应恢复为 3。把 CircleCollider2D 的 radius 改成 1，再运行，预计中心高度接近 1。
   若属性控件不可编辑，关闭编辑器后修改 YAML 中的 radius 再打开。
4. 如果球不动，检查是否暂停、是否启用物理、Ball 是否为 Dynamic。若球穿过平台，检查两者 X、
   平台的半宽、碰撞体和刚体是否在同一对象。可按[二维物理手册](engine-guide.md#physics2d)替换形状练习。

<a id="native-template"></a>

## 1.1 开发版　从模板创建独立 C++ 项目

本节需要带有 `bin/star-package/templates` 的开发包。在 x64 MSVC 开发终端中打开 PowerShell，
切到开发包根目录。选择一个新的或空的项目目录，项目名以字母或数字开头，只使用英文字母、数字、连字符和下划线。

```powershell
. ./environment.ps1
$project = Join-Path $HOME 'Star Games/Drop/Drop.starproject'
./bin/star.exe new --project $project --template 3d
./bin/star.exe add --project $project --component HitPoints
./bin/star.exe add --project $project --object EnemyAI
./bin/star.exe build --project $project
if ($LASTEXITCODE) { throw 'Check the compiler output before opening the project.' }
./bin/star-editor.exe "--project=$project" --d3d11
```

省略 `--template` 时创建空项目。`2d` 和 `3d` 都会生成地面、带刚体的球和计步组件。
在启动场景中选中 Ball，进入 Play 后检查 `game::Steps` 的 `count` 是否从 5 开始增长。
在编辑器中也可用 **File → New C++ Project** 创建、构建并打开项目，用 **Project → Add C++ Type**
添加类型。生成的头文件放在 `source/objects` 和 `source/components`，CMake 在 `Build/native` 生成注册代码。

停止 Play，在 `source/objects/runner.hpp` 末尾临时加入 `#error test`，选择 **Project → Build and Reload**。
编译失败后旧模块仍可使用。打开 Console，点击错误旁的 **Source** 查看源文件和行号。
删除该行，保存后再次构建。关闭项目后可从 **File → Open Project** 的最近列表重开，
仅对可信项目允许运行原生模块。若只复制了源码和内容，先运行 `star build --project` 并传入项目文件路径。

### 验证实例和发布包

在编辑器里停止 Play，选中 Ball，选择 **Save as Prefab...**，输入 `Ball` 并保存。
在 **Content** 双击两次新资产。选中第一个实例，在 `game::Steps` 中把 `count` 改成 10 并按 Enter。
第二个实例仍为 5。在 **Field values** 点 **Revert** 回到 5，再改为 10，点 **Apply to Prefab**。
没有局部修改的实例应同步到 10。最初创建资产的 Ball 仍为 5。保存场景，关闭重开，进入 Play 核对计步。

使用本版模板和配套的完整开发包，在包根目录执行以下命令。首次执行会构建静态引擎。
使用专门的 Shipping 构建目录，输出目录中不能已有同名 ZIP。

```powershell
. ./environment.ps1
$ship = "$PWD/drop-shipping"
./shipping.ps1 -Build $ship
$licenses = (Get-ChildItem ./licenses/*.txt | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
./bin/star.exe build --project $project
if ($LASTEXITCODE) { throw 'Fix the module build before packaging.' }
./bin/star.exe package --project $project --platform windows --config shipping `
    --build-dir $ship --output "$PWD/drop-release" --license-files $licenses `
    --vc-redist "$PWD/tools/vc_redist.x64.exe"
if ($LASTEXITCODE) { throw 'Check the module revision and Cook diagnostics.' }
Expand-Archive ./drop-release/Drop.zip ./drop-test
./drop-test/Drop/Drop.exe --verify
if ($LASTEXITCODE) { throw 'Startup verification failed.' }
```

也可以在 **Build and Package** 填写配置好的 Shipping 构建目录、输出位置和许可文件列表。
打包会从模板项目的 source 目录静态链接模块，核对源文件摘要、对象名、组件和反射字段，再运行暂存游戏一帧。
出现 module mismatch 时先执行 Build and Reload，确认两种配置注册了相同的类型和字段。
旧模板没有源码摘要时，从同一开发包新建空项目，将其中的 CMakeLists.txt 和 module.cpp.in
与旧项目 source 下的同名文件对照合并。保留原 game.hpp 中的模块身份和自定义构建逻辑。
手工接入的模块仍需按[静态发布教程](#static)指定目标，未提供源码摘要时仅核对描述符。

<a id="native"></a>

## 编程路线一　写一个会计步的对象

目标是让一个 `demo::Runner` 每次 Tick 增加一步。先在独立程序中验证从 5 到 6，再让编辑器和 Cook 读取同一类型。
这条路线独立于前面的 `course`。按[安装说明](engine-guide.md#install)进入 x64 开发终端的 PowerShell，
切到完整开发包根目录。新建以下目录，后续编辑文件均保存为 UTF-8。

```powershell
. ./environment.ps1
if ((Test-Path ./runner) -or (Test-Path ./runner-game)) { throw 'Choose fresh folders' }
New-Item -ItemType Directory ./runner
Copy-Item ./starter ./runner-game -Recurse
```

### 第一步　定义数据

创建 `runner/steps.hpp`。一个组件只保存数据。特化 `ComponentTraits` 提供稳定的全限定名，
C++ 查询与场景文件通过它对应。使用项目独有的非零模块 ID，本例选 8101。

```cpp
#pragma once

#include "scene/game_module.hpp"

namespace demo {

inline constexpr star::reflect::ModuleId module_id = 8101;

struct Steps {
    int count = 0;
};

} // namespace demo

template <> struct star::ComponentTraits<demo::Steps> {
    static constexpr auto name = "demo::Steps";
};
```

### 第二步　定义行为并注册两个类型

创建 `runner/runner.cpp`。Runner 可默认构造，开启 Tick。组件缺失时跳过。
这里统计回调次数，不能用作真实时间或移动距离。`count` 达到上限时停止计数。

```cpp
#include "steps.hpp"

#include <array>
#include <limits>

namespace demo {

class Runner final : public star::GameObject {
  public:
    Runner() { setTickEnabled(true); }

  private:
    void onTick(float) noexcept override {
        auto *steps = tryGetComponent<Steps>();
        if (steps && steps->count < std::numeric_limits<int>::max()) {
            ++steps->count;
        }
    }
};

} // namespace demo

extern "C" __declspec(dllexport) const star::GameModuleDescriptor *StarGetModuleDescriptor() noexcept {
    using demo::Steps;
    static const std::array properties{star::reflect::makeProperty<Steps, int, &Steps::count>("count")};
    static const star::reflect::TypeInfo steps{
        star::componentTypeId<Steps>(), star::ComponentTraits<Steps>::name, star::reflect::TypeKind::Struct,
        sizeof(Steps), alignof(Steps), properties, star::reflect::makeTypeOps<Steps>(), demo::module_id, 1, nullptr};
    static const std::array components{&steps};
    static const std::array objects{star::makeGameObjectType<demo::Runner>("demo::Runner")};
    static const star::GameModuleDescriptor descriptor{
        star::game_module_abi_version, demo::module_id, "Runner", components, objects};
    return &descriptor;
}
```

`makeProperty` 绑定存档名与成员地址。`TypeInfo` 记录身份、大小、对齐、字段、构造复制销毁操作、
所属模块和版本。所有数组都要在描述符被使用期间存活。新增字段时同时更新结构体和属性表，重新构建所有使用者。
`makeGameObjectType` 提供工厂，只有实际创建 Runner 才会执行它的回调。

### 第三步　写一个不依赖画面的验证程序

创建 `runner/check.cpp`。程序按类型 ID 请求派生对象，等场景提交后再添加组件。
若改用 `createObject("Runner")` 得到普通对象，即使同名且有 Steps，也不会执行 Runner 的 Tick。

```cpp
#include "steps.hpp"
#include "scene/world.hpp"

#include <cstdio>

int main() {
    star::World world;
    if (!world.loadGameModule("runner.dll")) {
        return 1;
    }
    const auto created = world.createScene();
    if (!created) {
        return 2;
    }
    auto &scene = **created;
    const auto token = scene.queueSpawn("Player", star::reflect::makeTypeId("demo::Runner"));
    if (!token || !scene.commitCommands()) {
        return 3;
    }
    const auto player = scene.resolve(*token);
    const demo::Steps initial{5};
    if (!scene.findObject(player) ||
        !scene.queueAddComponent(player, star::componentTypeId<demo::Steps>(), &initial) ||
        !scene.commitCommands()) {
        return 4;
    }
    if (!world.beginPlay() || !world.tick(1.0F / 60.0F)) {
        return 5;
    }
    const auto *steps = scene.findComponent<demo::Steps>(player);
    if (!steps || steps->count != 6) {
        return 6;
    }
    std::printf("Steps = %d\n", steps->count);
    return world.endPlay() ? 0 : 7;
}
```

### 第四步　构建并运行

创建 `runner/CMakeLists.txt`。这里使用 Windows Development SDK 和 Ninja 单配置生成器。

```cmake
cmake_minimum_required(VERSION 3.28)
project(Runner LANGUAGES CXX)
find_package(StarEngine CONFIG REQUIRED COMPONENTS Scene)
add_library(runner MODULE runner.cpp)
add_executable(runner-check check.cpp)
foreach(target IN ITEMS runner runner-check)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_definitions(${target} PRIVATE STAR_DEVELOPMENT=1)
    target_compile_options(${target} PRIVATE /permissive- /utf-8 /Zc:__cplusplus)
    target_link_libraries(${target} PRIVATE Star::Scene)
endforeach()
```

```powershell
cmake -S ./runner -B ./runner-build -G Ninja -DCMAKE_BUILD_TYPE=Development `
    "-DStarEngine_DIR=$PWD/sdk/lib/cmake/StarEngine"
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build ./runner-build
if ($LASTEXITCODE) { throw 'Build failed' }
Push-Location ./runner-build
try {
    ./runner-check.exe
    if ($LASTEXITCODE) { throw "Runner check failed at $LASTEXITCODE" }
} finally {
    Pop-Location
}
```

预期打印 `Steps = 6` 并返回 0。退出码 1 检查 DLL 路径、依赖和导出名，2 检查场景创建，
3 检查对象注册名，4 检查组件元数据和句柄，5 检查运行阶段，6 检查 Tick 开关和初值，7 检查停止过程。

## 编程路线二　在场景中使用 Runner

关闭编辑器，复制 DLL。把 `Modules` 写入 `runner-game/starter.starproject` 顶层，只添加一次。
若项目已有 Modules 列表，将 DLL 加入现有列表。

```powershell
Copy-Item ./runner-build/runner.dll ./runner-game/
Add-Content ./runner-game/starter.starproject 'Modules: ["runner.dll"]' -Encoding UTF8
```

用以下内容替换 `runner-game/Content/start.scene`，保留同名元数据。注意两个 Type 所处的缩进层级。

```yaml
StarFile: Scene
Version: 1
Scene: {Name: Start}
GameObjects:
  - Guid: "00000000000000000000000000008101"
    Order: 0
    Name: Player
    Type: "demo::Runner"
    Components:
      - {Type: "star::Transform", position: [0, 0, 0]}
      - {Type: "demo::Steps", count: 5}
```

```powershell
./bin/star-editor.exe --project=./runner-game/starter.starproject --d3d11
```

选中 Player，展开 demo::Steps 检查 count。开始 Play 后暂停，记录当前数字，执行 Step，比较前后数值。
持续运行期间可能已经走过很多帧。Stop 后检查编辑值仍为 5。再创建一个普通对象，
通过 Add Component 添加 demo::Steps，初值应为 0。它没有 Runner 行为。保存场景后关闭编辑器。

```powershell
./bin/star.exe cook --project ./runner-game/starter.starproject --platform windows --config shipping
if ($LASTEXITCODE) { throw 'Runner cook failed' }
```

Cook 成功说明工具能加载项目和模块并生成派生内容。发布还需把同一套类型静态链接进游戏，
详见[构建指南第 4 节](build.md)。不要直接把这份 DLL 放进前面的 Starter 发布包。

<a id="static"></a>

## 编程路线三　把 Runner 随游戏发布

保留 `runner-game/runner.dll` 供 Cook 使用。新建 `runner-static` 文件夹，创建
`runner-static/CMakeLists.txt`。它由引擎源码项目通过 `add_subdirectory` 引入，直接复用第二步的源文件。
这里用编译定义给静态入口取唯一名称，动态模块仍然导出 `StarGetModuleDescriptor`。

```cmake
add_library(runner-static STATIC ../runner/runner.cpp)
target_compile_features(runner-static PRIVATE cxx_std_23)
target_compile_definitions(runner-static PRIVATE StarGetModuleDescriptor=getRunnerDescriptor)
target_link_libraries(runner-static PRIVATE Star::Scene)
```

从开发包根目录执行。确保目录名与前文一致，项目名仍为 `Starter`，输出位置未被使用。
首次生成 Shipping 构建树需要等待引擎编译。配置时等号左边是静态库目标，右边是具有 C 链接的描述符函数名。

```powershell
. ./environment.ps1
$ship = "$PWD/runner-shipping"
./shipping.ps1 -Build $ship
cmake -S ./source -B $ship "-DSTAR_GAME_MODULE_PROJECT=$PWD/runner-static" `
    "-DSTAR_GAME_STATIC_MODULES=runner-static=getRunnerDescriptor"
if ($LASTEXITCODE) { throw 'Static configuration failed' }
cmake --build $ship --target StarGame
if ($LASTEXITCODE) { throw 'Static build failed' }
$licenses = (Get-ChildItem ./licenses/*.txt | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
./bin/star.exe package --project "$PWD/runner-game/starter.starproject" --platform windows --config shipping `
    --build-dir $ship --output "$PWD/runner-release" --vc-redist "$PWD/tools/vc_redist.x64.exe" `
    --license-files $licenses
if ($LASTEXITCODE) { throw 'Runner package failed' }
Expand-Archive ./runner-release/Starter.zip ./runner-unpacked
./runner-unpacked/Starter/Starter.exe --verify
if ($LASTEXITCODE) { throw 'Runner verification failed' }
```

发布前核对自己的依赖许可，并在目标机器试运行。若编辑器能读场景而游戏报告类型缺失，
先确认打包使用了 `runner-shipping`，再检查 DLL 和静态库是否从同一版字段与类型名构建。
