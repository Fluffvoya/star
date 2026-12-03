# M6 阶段 04 Box2D 世界与刚体

- 日期：2026-12-03
- 实现分支：`feat/m6-physics-2d`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Box2D 3.1.1

## 交付

- 新增 `Star::Physics` 的 2D 世界接口。启用 `STAR_BUILD_PHYSICS=ON` 后，vcpkg 清单选择 `physics` 特性并固定 Box2D 3.1.1。公开接口使用 Star 句柄、向量和调用方提供的 64 位标识。
- 支持静态、运动学及动态刚体，提供盒形和圆形碰撞体、速度、冲量、60 Hz 固定步进和接触进入/离开事件。
- 最近射线命中支持层掩码与忽略刚体。Box2D 任务经 Star Jobs 提交，步进返回前完成等待。当前每个世界使用一个 Box2D 工作槽位。

## 验证

- 使用仓库 vcpkg 注册表显式固定 Box2D 3.1.1，在 Windows 构建中启用 `Star::Physics`。`physics-tests` 与 `StarPhysicsPublicHeadersCheck` 通过。
- 测试覆盖动态刚体下落、接触进入和离开、过滤查询、销毁与重用后的过期句柄、运动学刚体移动，以及带活跃刚体的世界销毁。
- 启用物理模块后，完整构建和 18 项 CTest 通过。当前配置未启用反射生成器测试。

## 阶段边界

失效碰撞体对应的离开事件在复制后端事件时跳过。场景组件同步、更多碰撞体与查询、2D 关节和角色控制器、瓦片碰撞以及多工作槽位均待后续阶段。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
