# M6 阶段 14 3D 凸包与复合碰撞体

- 日期：2026-12-04
- 实现分支：`feat/m6-convex-colliders`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Jolt 5.2.0#1，CoACD 1.0.14

## 交付

- 3D 刚体支持点集凸包和多个凸包组成的复合碰撞体。Physics 从刚体局部坐标中的点构建形状，运行时保持独立于编辑器分解算法。
- 多个子形状的接触按刚体对统计。首个子接触产生进入事件，最后一个移除时产生离开事件，刚体销毁时清理关联接触状态。

## 验证

- `physics-tests` 验证动态复合体落地、同一刚体对去重、子形状无效输入与刚体清理。Physics 公开头文件通过独立编译。
- `asset-pipeline-tests` 从缓存读取 L 形网格的 CoACD 凸包并构建 Jolt 复合体。射线命中两条边并穿过凹口。

## 阶段边界

本阶段连接资产管线数据和物理运行时。Star Editor 的凸分解导入面板和场景资产引用待接入。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
