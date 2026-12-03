# M6 阶段 11 输入动作资产与重绑配置

- 日期：2026-12-03
- 实现分支：`feat/m6-input-assets`
- 验证环境：Windows x64 MinGW-w64 16.2，Development

## 交付

- `InputActions` 读取带类型和版本的 YAML，定义有顺序的上下文、动作及绑定。资产支持命名键盘、鼠标和手柄控件，以及轴分量、方向、缩放和死区。[样例资产](../../../samples/gameplay-input.yaml)由两项 M6 示例共用。
- 用户配置通过上下文、动作和稳定绑定 ID 覆盖控件。绑定重新排序后仍可定位，重复或无效配置不会覆盖已有文件。配置使用同目录临时文件写入，再替换目标文件。
- 2D 示例中按 F4 重新绑定跳跃键，设置保存至 `platformer-bindings.yaml`。两个示例均可通过 `--bindings=path` 加载指定配置。

## 验证

- `input-tests` 验证命名控件、拒绝不支持的版本与无效或重复绑定、配置保存与重读，以及默认动作实例与用户配置的隔离。
- `platformer-verify` 和 `push-boxes-verify` 均从 YAML 资产读取默认设置后通过。Input 和 Platform 的公开头文件独立编译通过。
- Windows x64 Development 完整构建和 21 项 CTest 全部通过。

## 阶段边界

运行时使用版本化 YAML 资产。资产数据库注册、更多输入修饰器和编辑器动作面板待后续接入。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
