# M8 阶段 09 混合节点与 Windows 总验收

- 日期 2026-12-08
- 实现分支 `feat/m8-authored-blends`

动画图状态可用 `BlendSpace` 绑定一维或二维数值参数并指定阈值与片段网格，用 `Layers` 声明片段、权重、控制参数和关节遮罩。混合片段按参考片段的播放相位同步。状态事件使用参考时间轴，根平移按基础片段权重合成。场景测试从 YAML 加载二维混合空间及遮罩叠加层，核对根平移、事件、关节姿态和蒙皮顶点。

| 验收 | Windows x64 MinGW Development 结果 |
| --- | --- |
| 骨骼及精灵动画 | 通过 glTF、FBX 蒙皮导入和烘焙，动画图、遮罩、根平移、事件、双骨 IK 与精灵播放测试通过 |
| 游戏 UI | 通过 Yoga 布局、样式、鼠标与键盘事件、手柄导航、HarfBuzz 排版、MSDF、CJK 字形回退及字符串本地化测试 |
| 示例游戏 | Signal Run 有可操控的骨骼角色、主菜单、设置菜单和 HUD。Platformer 验证精灵动画 |
| 完整回归 | CTest 32/32，包括公共头、独立游戏模块和既有 Vulkan、D3D12 测试。关闭骨骼动画及游戏 UI 选项时，Scene 亦构建通过 |
| Vulkan 实机 | RTX 5060 Laptop GPU 上同步验证通过，Signal Run 呈现 360 帧，使用 `zh-CN` 并收集四个信标 |

场景提供 CPU 蒙皮与根关节平移提取。Signal Run 支持文件式 UI 重载。可视化动画图和 UI 编辑器、BiDi 按规划属于后续阶段。Linux x64 复验见 [Linux 验收](10-linux-acceptance.md#m8-动画与游戏-ui)，macOS arm64 仍待验收。

示例命令见 [Signal Run Vulkan 验收报告](06-showcase.md)。
