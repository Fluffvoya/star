# Star Engine 1.0 入门教程

用 Windows x64 开发包制作一个有两个定位点的场景，观察预览如何隔离修改，再把同一场景做成可验证的游戏包。
定位点没有可见模型，本练习通过对象名称、坐标和资产登记表验收。想体验带画面和操作的游戏，
见[手册中的两款示例](engine-guide.md)。

完整解压开发包，用 PowerShell 进入能看到 `start.cmd` 的目录。前三课使用随包工具。
第四课还需匹配的 MSVC x64、Windows SDK 和 LLVM，详见[构建指南](build.md)。
按顺序操作，保留模板原件。重复练习时请换一个新的工作目录名并同步修改后面的路径。

## 第一课　建立出生点和终点

```powershell
if (Test-Path ./course) { throw 'Choose a new project folder' }
Copy-Item ./starter ./course -Recurse
./bin/star-editor.exe --project=./course/starter.starproject --d3d11
```

1. 在 **Hierarchy** 选中 `Origin`，在 **Inspector → Object Name** 输入 `Spawn` 并按 Enter。
   保留原点坐标。把鼠标放到 **Object ID** 上，记下这个对象的 GUID。
2. 点击 **Create Object**，选中新对象，同样改名为 `Goal`。在 **Transform** 中将位置的 X 改为 5，
   Y 和 Z 保持 0。单击 x 输入框，按 Ctrl+A 选中旧值，输入 5，按 Enter 确认。
3. 按 Ctrl+S，关闭编辑器。只重跑上面最后一行。确认两个名字都在，`Goal` 的 X 仍为 5。
   若只看到 `Origin`，检查命令中的目录。双击 `start.cmd` 会打开模板。

## 第二课　选择要保留的预览修改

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
旁边的 `.meta` 标识整份场景资产。下一课用的是这个资产 GUID。

## 第三课　追踪场景如何进入游戏包

```powershell
./bin/star.exe cook --project ./course/starter.starproject --platform windows --config shipping
if ($LASTEXITCODE) { throw 'Cook failed' }
$cooked = './course/Build/windows/Cooked'
Get-Content "$cooked/asset-registry.yaml"
Get-ChildItem $cooked
```

对照 `start.scene.meta`，在登记表的 `Assets` 下找到同一 GUID。模板对应
`9a4bdf5d5a314f16aeab8e56838dc36d`。核对类型为 `Scene`、`File` 指向存在的 .bin，并确认目录里有 `Game.pak`。
两名对象同属一个场景，因此本课只会 Cook 一份场景资产。若登记表里找不到它，先核对
`starter.starproject` 的 `StartupScene` 和场景旁的元数据。命令失败时不要用上次留下的文件判断成功。

## 第四课　验证独立的 Shipping 游戏

在 x64 MSVC 开发终端中启动 PowerShell，回到同一开发包根目录。
使用前三课的项目，不要再次复制 starter。保持项目名 `Starter`，暂不添加自定义模块。

```powershell
. ./environment.ps1
$ship = "$PWD/course-shipping"
./shipping.ps1 -Build $ship
$licenses = (Get-ChildItem ./licenses/*.txt | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
./bin/star.exe package --project "$PWD/course/starter.starproject" --platform windows --config shipping `
    --build-dir $ship --output "$PWD/course-release" --vc-redist "$PWD/tools/vc_redist.x64.exe" --license-files $licenses
if ($LASTEXITCODE) { throw 'Package failed' }
Expand-Archive ./course-release/Starter.zip ./course-unpacked
./course-unpacked/Starter/Starter.exe --verify
if ($LASTEXITCODE) { throw 'Game verification failed' }
```

最后一条检查通过，说明解压出的程序通过了自身的验证。目录名 `course` 只改变了项目路径，
压缩包和程序仍用项目名 `Starter`。再次发布时换用新的输出和解压目录，避免混入旧版本。
图形和交互仍需在目标机器实际运行检查。

接下来可在另一份项目副本中按[使用手册](engine-guide.md)第 4 节接入 C++ 模块。
发布带模块的游戏还要按[构建指南](build.md)第 4 节配置静态注册。
