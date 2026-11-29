# M5-15 检视器添加组件与分离窗口同步呈现

- 分支 `fix/m5-editor-inspector-and-present`
- 验证环境为 Linux x64、X11、Vulkan，使用 NVIDIA GeForce RTX 5060 Laptop GPU。

## 交付

- 在层级中选择对象后，可从检视器的 `Add Component` 菜单添加 Camera、Light、MeshRenderer 和已注册的游戏模块组件。菜单隐藏对象已有的组件，新增组件使用类型的默认值并支持撤销、重做和场景保存。
- 分离面板的 Vulkan 交换链与主窗口一样启用垂直同步，避免回退到可能产生撕裂的立即呈现模式。

## 验证

| 项目 | 结果 |
| --- | --- |
| `linux-dev` 构建和 CTest | 19/19 通过，包含默认值、重复添加、撤销/重做、保存重开以及游戏模块组件测试 |
| 检视器 | 在真实编辑器中通过 SDL 输入创建对象，点击 `Add Component` 添加 Camera，保存后确认场景 YAML 包含 `star::Camera` |
| 分离面板 | 使用分离的 Statistics 面板运行 60 帧。确认主窗口与分离面板均请求 Vulkan FIFO 呈现，Vulkan 同步验证无报错 |

实机验证覆盖上述 Linux X11 路径。用户原始显示环境中的撕裂仍待复测，Windows 和 macOS 的编辑器验收仍待进行。
