# 动画和蒙皮资产 Cook

启用 STAR_BUILD_SKELETAL_ANIMATION 后，glTF 和 FBX 可用 SkinnedModel、Skeleton、AnimationClip 子资产类型导入第一份蒙皮网格、配套骨架和按名称选定的片段。一次 Cook 复用同一源的导入结果，外部 glTF 缓冲区沿用 Content 路径检查。支持校验已有 .ssm、.ssk 和 .san。打包时检查启动器是否启用了骨骼动画，同时修复平台字符串比较以确保可靠收集 Agility SDK。

.animgraph 转为二进制并追踪状态、混合空间和叠加层片段。.spriteanim 追踪图集、检查区域。回归测试覆盖动画图错用纹理作为片段的诊断。

本机用带外部缓冲区的 glTF 烘焙出场景、网格、骨架、动画图和片段。独立 Windows ZIP 用精简 PATH 分别通过 D3D12 和 Vulkan 首帧呈现检查。Development 动画、场景、资产管线、编辑器和 Cook 测试 5/5 通过，Shipping 场景测试通过。首帧检查不证明逐帧变形，Vulkan 静态路径仍只上传首帧几何体。
