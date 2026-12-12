# Pak 增量补丁

- 实现分支 `feat/m9-pak-patches`

`star patch <base.pak> <updated.pak> <output.pak>` 比较两份完整 Pak 的条目，输出新增资产与内容或依赖元数据变化的资产。当前补丁表示只支持新增和覆盖。如果更新移除了资产，工具拒绝生成补丁，要求替换基础包。

启动器先挂载 Game.pak，然后按文件名挂载同目录下 `Patches/*.pak`，后挂载的条目优先。游戏清单与启动场景使用同一挂载优先级。

Windows x64 MinGW 的资产测试和 Cook 命令测试通过。Shipping 启动测试用真实 Cook 产物生成补丁，并在运行时验证补丁中的游戏清单覆盖基础清单。缺失基础 Pak、元数据变更和删除资产诊断均已覆盖。
