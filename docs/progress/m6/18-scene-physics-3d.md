# M6 阶段 18 3D 物理场景组件

- 日期：2026-12-04
- 实现分支：`feat/m6-scene-physics-3d`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Jolt 5.2

## 交付

- Scene 通过 World 的固定步驱动 Jolt，支持独立的 `RigidBody3D` 和盒、球、胶囊、圆柱、凸包碰撞体组件。场景文件保存组件配置，编辑器检视器支持修改刚体运动类型及撤销重做。
- Scene 将位置与旋转同步到刚体，模拟后将结果写回活动的运动学和动态对象。运行时支持按对象句柄设置线速度和施加冲量。删除组件、停用对象或结束试玩会清理对应刚体。
- 给根对象添加 `RigidBody3D` 和 `ConvexCollider3D` 即可加载烘焙产物。凸包组件可指定模型 Guid，留空时使用 `MeshRenderer` 的模型。编辑器内试玩从项目的 `Content/Colliders` 加载，其他运行入口可在场景首个 3D 物理步之前配置目录。

## 验证

- `scene-tests` 覆盖场景 YAML 往返、缺失烘焙文件后重试、复合体分离区域的碰撞、固定步同步、静态刚体移动、施加冲量及停止试玩后的清理。
- `editor-tests` 通过检视器使用的同一命令验证刚体运动类型编辑、无效值拒绝及撤销重做。
- `physics-tests`、`asset-pipeline-tests`、公共头检查和两个示例的脚本验证通过。完整构建通过。

## 阶段边界

场景绑定当前要求根对象持有单个 3D 碰撞体组件，烘焙的一个组件可包含多个凸包。角色控制器、关节和查询接口可在独立 Jolt 世界使用。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
