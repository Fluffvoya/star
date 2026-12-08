# M6 阶段 20 Windows 总体验收

- 日期：2026-12-04
- 实现分支：`docs/m6-windows-acceptance`
- 验收基线：`7ea6f3a`（PR #108 合并后的 `main`）
- 环境：Windows x64 MinGW-w64 GCC 16.2，Development，Ninja，vcpkg `x64-mingw-dynamic`
- 实际后端：NVIDIA GeForce RTX 5060 Laptop GPU 上的 Vulkan，启用 Khronos 验证层与同步验证。3D 示例启动了默认音频设备。

## 结果

| 实现方案要求 | Windows 验收结果 |
| --- | --- |
| 3D 角色行走、推箱和音效 | 无窗口脚本把箱子推到 `x=4.03846`，播放 4 次空间音效并检测到非零 PCM，峰值 `0.0625677`。Vulkan 演示实机呈现 240 帧，默认音频设备启动，播放 4 次音效，箱子抵达 `x=4.63762`。 |
| 2D 瓦片地图与平台跳跃 | 脚本完成跳跃并到达终点，编辑后的关卡保存并重载成功。Vulkan 实机呈现 30 帧。 |
| Jolt 和 Box2D v3 | 物理和场景测试通过，覆盖刚体、固定步同步、碰撞、查询、角色和关节。2D 和 3D 场景通过各自的物理世界运行。 |
| CoACD 凸分解 | 编辑器实测闭合模型烘焙、同参数命中缓存、修改种子后重算和开放模型错误。自动测试使用真实 CoACD 拆分 L 形网格，Jolt 可从保存的凸包恢复复合碰撞体。 |
| miniaudio | 流式、总线、离线混音和场景音源生命周期通过测试。3D 示例覆盖实机默认设备。 |
| 动作映射 | 输入测试通过，覆盖键鼠、模拟手柄设备、动作映射优先级、绑定配置、平滑、长按和多击。 |
| 精灵、图集与地图编辑器 | 精灵 Vulkan 测试通过。Star Editor 实测多图层编辑、矩形与连通区域填充、保存并重开。运行时测试从地图图层生成区块网格。 |

完整构建通过，串行 CTest **21/21** 通过。两个 Vulkan 示例的输出中没有验证层错误。阶段 16 的并行测试曾遇到 Windows 已知的 `jobs-worker-count` 退出超时，单项复跑与本次总体验收均通过。

## 复验

按 [Windows 构建与测试指南](../../windows-build.md) 准备编译器、vcpkg、Slang、SPIR-V 工具和 Vulkan 验证层。验收配置启用 Physics、AssetPipeline、CoACD 和 Editor。在构建目录名与本次一致且 Vulkan 验证层路径已配置时，可以从仓库根目录执行下列命令。

```powershell
cmake --build build/m6-win-dev --parallel 8
ctest --test-dir build/m6-win-dev --output-on-failure --parallel 1
$env:VK_LAYER_VALIDATE_SYNC = '1'
./build/m6-win-dev/bin/star-platformer.exe --frames=30 --validation
./build/m6-win-dev/bin/star-push-boxes.exe --demo --frames=240 --validation
```

## 验收边界

- Linux x64、macOS arm64、Windows MSVC 和实体手柄尚未验证。本机构建缺少 libclang，未启用头工具生成验证。
- [场景音频](15-scene-audio.md) 当前通过 Guid 注册文件路径。[3D 场景组件](18-scene-physics-3d.md) 当前面向根对象，角色和关节通过独立运行时 API 使用。[瓦片地图编辑器](19-editor-tilemaps.md) 使用色调预览，图集纹理预览、自动瓦片规则与 Scene 瓦片组件尚未接入。
- 后续在[阶段 21](21-component-gap-closure.md) 补上头工具生成验证、物理角色与关节组件、2D 新碰撞体与关节、精灵与瓦片地图场景组件；音频资产、图集资产、自动瓦片规则与 2D 光照仍未完成。
