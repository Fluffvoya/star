# M5-14 内容浏览器模型摆放

- 分支 `feat/m5-content-model-placement`
- 验证环境为 Linux x64，使用 Wayland 和软件 Vulkan 完成拖放验证。

## 交付

- 内容浏览器列出带有资产元数据的 OBJ、FBX、glTF 模型。双击在原点创建对象，拖入场景视口则将对象放在指针射线与地面的交点。射线无有效交点时使用原点。
- 摆放命令同时创建对象、挂载 MeshRenderer 并选中对象。撤销移除对象，重做恢复原对象 GUID、模型引用和位置。
- 前向渲染器的输入校验可在缺少 Vulkan 后端的配置中编译。

## 验证

| 项目 | 结果 |
| --- | --- |
| `linux-dev` 构建及 CTest | 19/19 通过，包含 Vulkan 场景绘制和交换链呈现 |
| 模型拖放 | 在 Wayland HiDPI 会话将 OBJ 拖入空场景，保存后确认 YAML 含模型 GUID 和非原点落点 |
| 编辑器命令 | 自动测试验证摆放、撤销和重做后的对象身份与模型引用 |
| 不含 AssetPipeline 和 Vulkan 的构建 | 在独立构建目录编译并链接 `StarEditor` |

拖放实测使用 OBJ。Windows x64 和 macOS arm64 的编辑器验收仍待进行。
