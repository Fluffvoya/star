# M9 阶段 04 材质变体清单与 Vulkan 前向 PSO 预热

- 日期 2026-12-10
- 实现分支 `feat/m9-shader-variants`

Cook 从可达材质和静态网格提取着色器、混合、光照、双面和深度状态，排序去重后将版本化清单写入 Game.pak。引擎内置前向着色器通过稳定 GUID 标识。Vulkan 前向渲染器可以读取该包，在初始化期间使用 VkPipelineCache 创建清单及当前网格实际需要的颜色管线。

Windows x64 MinGW Development 实测通过 4/4 项 CTest，包括资产测试、Cook 命令、原有 Vulkan 前向场景及从新生成的 Pak 读取清单后的前向场景。两项 Vulkan 测试均启用了验证层，实际渲染并检查了截取的画面。

本阶段覆盖内置静态前向渲染。着色器字节码仍由现有构建规则提供。D3D12、Metal 预热、自定义着色器组合及 Shipping 启动接入仍待完成。Linux x64 复验见 [Linux Vulkan 与 Cook 验收](06-linux-acceptance.md)。
