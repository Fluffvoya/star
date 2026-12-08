# M7 阶段 04 Metal RHI 三角形呈现与缓冲区

- 日期为 2026-12-08，分支为 `feat/m7-metal-presentation`。
- macOS 接入 Metal 设备、Slang MSL 着色器、图形管线和 SDL/CAMetalLayer 呈现。三角形样例在 macOS 默认选择 Metal，也可显式传入 `--metal`。
- 上传和回读缓冲区使用共享存储，GPU 私有缓冲区使用 MTLHeap。分配器复用有合适空闲空间的堆，命令列表使用 blit 编码器执行复制。
- Metal 图形管线注册到设备持有的内存二进制档案。档案不可用或管线创建失败时重试普通管线创建，跨进程档案持久化仍待实现。
- 窗口操作应在主线程完成。交换链图像句柄用于当次获取与呈现，呈现完成后释放 drawable 和句柄。

## 依赖

使用 Apache 2.0 许可的 Apple 官方 metal-cpp 子模块，固定到 macOS 15.2 SDK 对应的提交 `9b4029d993648571595451f3b965c7c438fb7dc4`。该版本号指头文件快照，本文尚无最低运行系统的实测结果。CMake 通过 Ninja 构建，并链接 Metal、Foundation 和 QuartzCore。[Apple metal-cpp](https://github.com/apple/metal-cpp/tree/9b4029d993648571595451f3b965c7c438fb7dc4)

## 本阶段验证

| 检查 | 结果 |
| --- | --- |
| Windows RHI 公共头与 `rhi-tests` | 通过 |
| Windows D3D12 复制回读和三角形 | 通过 |
| Windows Vulkan 三角形 | 开启验证层和同步验证，呈现 12 帧 |
| Windows 上的 Metal 选择 | 明确返回后端不可用 |
| Slang MSL | 顶点与片元代码生成通过，检查入口名、阶段属性和源串 |
| macOS arm64 原生构建、MSL 编译、回读和呈现 | 暂缓，尚未运行 |

macOS 验收入口已配置。恢复验收时，在安装 Slang 和依赖的 macOS arm64 环境运行以下命令。

```bash
git submodule update --init --recursive
cmake --preset mac-dev -DSTAR_TEST_METAL=ON
cmake --build --preset mac-dev --target StarPresentTriangle StarRHITests
MTL_DEBUG_LAYER=1 ctest --preset mac-dev -L metal
```

Metal argument buffers、bindless 与 GPU 驱动剔除留待 Modern 层级阶段。
