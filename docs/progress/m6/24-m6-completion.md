# M6 阶段 24 收尾与验收核对

- 日期为 2026-12-08，收尾分支为 `fix/m6-completion`。
- 复验基线为 `94160a3` 加本次修复，包含阶段 21–23 的全部提交。
- [实现方案 §20](../../architecture/implementation-plan.md#m6-物理音频输入2d) 的 M6 交付与两个示例均通过 Windows x64 MinGW 验收。Linux x64 结果见 [Linux 验收](../m8/10-linux-acceptance.md#m6-物理音频与-2d)。macOS arm64、Windows MSVC 和实体手柄仍待复验。

## 交付核对

| §20 交付 | 验收证据 |
| --- | --- |
| Jolt 和 Box2D v3 | 物理与场景测试覆盖刚体、碰撞、角色、关节、查询和生命周期。阶段 22 补齐瓦片轮廓碰撞体。[物理组件](21-component-gap-closure.md)、[瓦片碰撞](22-asset-and-2d-gaps.md) |
| 编辑器 CoACD 凸分解 | 阶段 20 实测闭合网格烘焙、参数变更触发重算、缓存命中和开放网格错误。本次复验通过资产管线和物理测试。[阶段 20 实机记录](20-windows-acceptance.md) |
| miniaudio | 场景音频组件、总线、流式播放和资源释放由自动测试覆盖。阶段 22 接入音频剪辑资产。本次示例分别验证离线混音和默认设备。[场景音频](15-scene-audio.md)、[音频剪辑资产](22-asset-and-2d-gaps.md) |
| 输入动作映射 | 输入测试覆盖键鼠、模拟手柄、上下文、重绑和动作修饰器。示例脚本通过动作映射驱动角色。[输入资产](11-input-assets.md)、[输入修饰器](16-input-modifiers.md) |
| 2D 管线 | Vulkan 精灵合批通过复验。阶段 20 实测瓦片地图编辑、保存与重开。阶段 23 交付 `.atlas` 导入、场景提取与编辑面板。[瓦片地图编辑器](19-editor-tilemaps.md)、[图集资产](23-sprite-atlas.md) |

本次修复了混合场景中的精灵提取。`buildSpriteScene` 提取直填 UV 的精灵和瓦片地图，`buildAtlasSpriteScene` 提取启用且命名了图集区域的精灵。同一场景中的两种精灵各走自己的入口，停用的图集精灵也不会因缺少图集而导致提取失败。场景回归测试同时覆盖这三种对象。

## 本次 Windows 复验

使用 Windows x64 MinGW-w64 GCC 16.2、Development、Ninja 和 `x64-mingw-dynamic`。构建启用 Physics、AssetPipeline、CoACD、Editor 与使用 libclang 的头工具。

| 检查 | 结果 |
| --- | --- |
| Development 构建 | 通过 |
| 串行 CTest | 23/23 通过，含两项反射生成测试、两个示例的脚本验证和 `sprite-vulkan` |
| `star-platformer --frames=30 --validation` | 在 NVIDIA GeForce RTX 5060 Laptop GPU 上呈现 30 帧。脚本验证另外覆盖跳跃到达终点和地图重载。 |
| `star-push-boxes --demo --frames=240 --validation` | 在同一 GPU 上呈现 240 帧，启动默认音频设备，播放 4 次音效，箱子抵达 `x=4.63762`。 |

精灵提取修复后重新构建，运行了完整 CTest 和两个窗口示例。两个窗口示例均启用了 Khronos 验证层和同步验证，运行输出未出现验证错误。复验命令见 [Windows 构建指南](../../windows-build.md)和[阶段 20 实机验收](20-windows-acceptance.md)。

## 剩余边界

- `.atlas` 编辑面板通过构建和编辑模型测试，面板交互与 GPU 纹理缩略图分别待实机验证和实现。独立 `.sprite`、自动图集打包、九宫格绘制和基于区域形状生成碰撞体尚未接入。Pak 烘焙属于 M9。
- 自动瓦片规则属于编辑器第二阶段。像素完美相机已具备视图参数和像素吸附，低分辨率目标与整数倍放大仍待接入。2D 光照在方案中为可选特性。
- 单向瓦片碰撞按接触法线过滤，高速运动仍可能短暂穿插。角色和关节的限制详见[阶段 21](21-component-gap-closure.md)和[阶段 22](22-asset-and-2d-gaps.md)。
