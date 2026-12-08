# M8 阶段 03 动画图、事件、根位移与双骨 IK

- 日期 2026-12-08
- 实现分支 `feat/m8-animation-graph`

Animation 提供 float、int、bool 和 trigger 参数，按转换列表顺序匹配。渐变可设置是否允许打断，打断时以当前权重作为新转换的起点。混合空间使用有序阈值，一维线性插值，二维按矩形网格双线性插值。Platformer 用同一个状态机选择 Idle 和 Walk。

动画时间轴支持按播放区间收集事件，保留循环边界和同帧顺序。骨骼采样器提供跨循环的根关节平移增量，并支持用模型空间目标约束直接相连的双骨链。

Windows x64 MinGW 上 Animation 公共头独立编译通过。`animation-tests` 和 `platformer-verify` 均通过，覆盖渐变打断、trigger 消耗、混合空间权重、循环事件、根位移和 IK 目标到达。Linux x64 和 macOS arm64 尚未验证。

阶段交付的是程序化动画图和运行时接口。图资产编辑与预览、骨骼事件主线程分发、角色控制器接线和模型导入仍待完成。
