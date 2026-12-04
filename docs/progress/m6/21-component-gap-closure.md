# M6 阶段 21 组件与生成器补齐

- 日期：2026-12-04
- 实现分支：`feat/m6-gap-closure`
- 基线：`e8d7f60`（PR #109 合并后的 `main`）
- 环境：Windows x64 MinGW-w64 GCC 16.2，Development，Ninja，vcpkg `x64-mingw-dynamic`；libclang 与 Clang 驱动来自 scoop 安装的 LLVM（`libclang.lib` + `libclang.dll`，Clang 驱动 23.x）

本阶段补齐 [阶段 20](20-windows-acceptance.md) 验收边界中记录的组件与生成器缺口，不改变任何架构决策。

## 生成器验证

此前 Windows 构建未提供 libclang，`StarHeaderTool` 与两项 `generated-reflection*` 测试未注册。本次在配置阶段显式提供 `STAR_LIBCLANG_INCLUDE_DIR`、`STAR_LIBCLANG_LIBRARY` 和 `STAR_CLANG_DRIVER` 后：

- `StarHeaderTool` 构建成功，模块头文件生成 `.gen.hpp` / `.gen.cpp` 正常参与编译。
- CTest 用例由 21 项增至 23 项，`reflection-tests`、`serialization-tests`、`generated-reflection` 与 `generated-reflection-incremental` 全部通过。

## 2D 物理

- 后端新增胶囊、凸多边形（三至八点，校验凸性与绕向）和链碰撞体；两点链退化为线段。新增距离、转动、棱柱与焊接关节，以及基于 `b2World_CollideMover`、`b2SolvePlanes`、`b2ClipVector` 的角色移动器，包含跳跃、贴地和台阶上行。
- 销毁刚体时先释放其关节，避免 Box2D 在析构阶段重复销毁。
- 场景组件新增 `CapsuleCollider2D`、`PolygonCollider2D`、`EdgeCollider2D`、`CharacterController2D`、`DistanceJoint2D`、`RevoluteJoint2D`、`PrismaticJoint2D`、`WeldJoint2D`，由 `ScenePhysics2D` 在阶段边界同步；关节按 `connected_body` 的 GUID 解析目标。
- `Scene::movePhysicsCharacter2D` 提供角色速度与跳跃输入。

## 3D 物理

- 后端新增 `MeshCollider`（三角网格，仅静态）与 `HeightFieldCollider`（方形高度场），随 Jolt 的 `MeshShapeSettings`、`HeightFieldShapeSettings` 创建。
- 场景组件新增 `MeshCollider3D`、`HeightFieldCollider3D`、`CharacterController3D`、`FixedJoint3D`、`HingeJoint3D`、`DistanceJoint3D`。
- `ScenePhysics3D` 新增角色与关节同步：角色从 `CharacterController3D` 创建并回写 `Transform`，关节在两侧刚体都存在后创建，刚体销毁或组件移除时释放。
- `Scene::movePhysicsCharacter3D` 提供角色输入。

## 2D 渲染

- 场景组件新增 `SpriteRenderer2D`（图集 GUID、UV 区间、尺寸、轴心、色调、层与顺序、翻转、Y 排序）和 `TilemapRenderer2D`（瓦片地图 GUID、每瓦片世界尺寸、层、Y 排序）。
- 新增 `buildSpriteScene(scene, content_directory)`：把精灵组件与瓦片地图图层烘焙为 `renderer::Sprite` 列表，输出图集 GUID 与排序标志。瓦片地图按 `<guid>.tilemap` 从内容目录读取，图块集按地图内记录的文件名读取，UV 由图块矩形与图集尺寸换算。
- Y 排序沿用 `buildSpriteMesh(sprites, sort_y)` 的既有实现，按层、层内顺序、精灵底边排序。

## 验证

- 物理测试新增 3 项：新碰撞体与非法输入、四类 2D 关节、2D 角色行走与跳跃。
- 场景测试新增 3 项：2D 角色组件、3D 角色与固定关节组件、精灵与瓦片地图快照。
- 完整构建通过，串行 CTest **23/23** 通过。

## 边界

- 本阶段只在 Windows x64 MinGW 上验证；Linux x64、macOS arm64 与 Windows MSVC 仍未复验。
- 音频仍通过 `World::registerAudioClip(Guid, 路径)` 注册，未接入 `AssetManager` 的资产类型。
- 精灵图集资产与纹理预览、自动瓦片规则、2D 光照、像素完美相机、`TilemapCollider2D` 尚未实现。
- 同一对象只保留一个关节（按 GUID 索引），多关节组合需后续扩展；2D 角色不推动动态刚体（其运动学胶囊只参与碰撞）。
- 实体手柄仍未在硬件上验证。
