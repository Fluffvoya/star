# M7 阶段 01 Slang 多目标构建

- 日期为 2026-12-08，分支为 `build/m7-shader-targets`。
- 本阶段覆盖[着色器语言决策](../../adr/0004-shader-language.md)中 M7 的三角形着色器构建路径。

## 交付

- `star_compile_slang` 根据后端选择 SPIR-V 1.6、SM 6.6 DXIL 或 MSL。三种输出均带 Slang JSON 反射和 Ninja 依赖文件，构建日志标明源文件、入口、阶段和目标后端。
- 原有 `star_compile_slang_spirv` 调用沿用原签名和 Vulkan 1.3 验证。需要生成 DXIL 或 MSL 时可单独构建对应的三角形着色器目标。

```powershell
cmake --build build/m6-win-dev --target StarPresentTriangle StarPresentTriangleD3D12Shaders StarPresentTriangleMetalShaders
ctest --test-dir build/m6-win-dev -R rhi-tests --output-on-failure
```

## Windows x64 验证

使用 Development、MinGW-w64、Ninja 和 Slang 2026.18.2。

| 检查 | 结果 |
| --- | --- |
| SPIR-V 顶点与片元变体 | 通过 `spirv-val --target-env vulkan1.3` |
| DXIL 顶点与片元变体 | 生成 DXIL 容器，检查容器标识和反射入口 |
| MSL 顶点与片元变体 | 生成 MSL 源码，检查阶段属性和反射入口 |
| 六份 JSON 反射 | 解析成功，阶段和入口名均与构建规则一致 |
| `rhi-tests` | 1/1 通过 |
| `star-present-triangle --frames=3 --validation` | 使用 Vulkan 呈现 3 帧，启用 Khronos 验证层及同步验证，运行输出无验证报错 |

DXIL 的 D3D12 管线创建和 MSL 的 Metal 编译、管线创建仍待对应后端验证。Linux Vulkan 尚待 M7 复验。
