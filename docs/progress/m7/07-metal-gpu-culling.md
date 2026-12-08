# M7 阶段 07 Metal Modern argument buffers 与 GPU 剔除

- 日期为 2026-12-08，分支为 `feat/m7-metal-gpu-culling`。
- Metal 3 且支持 Tier 2 argument buffers 的设备启用 Modern 缓冲区表。CPU 将 MTLBuffer 的 GPU 地址写入读和写两组指针，各 128 项。命令编码时声明 MTLHeap 驻留和显式写资源用法。[Apple argument buffers 文档](https://developer.apple.com/documentation/metal/managing-groups-of-resources-with-argument-buffers)
- 同一份 Slang 剔除逻辑生成 Metal 计算入口。计算管线使用二进制档案缓存，计算结束后由后续 render encoder 消费 GPU 生成的间接绘制参数。样例使用同一组 67 个输入和逐条回读核对。

## 本阶段验证

| 检查 | 结果 |
| --- | --- |
| Metal 剔除 MSL | Slang 生成通过，检查计算入口和参数布局。常量位于 buffer 0，地址表位于 buffer 1，包含两组各 128 个设备指针。 |
| D3D12 和 Vulkan 三角形复验 | 直接和 Modern 路径通过，两者均产生 29/67 条可见间接绘制 |
| Windows 相关 CTest | 6/6 通过，RHI 公共头独立编译通过 |
| macOS arm64 原生构建与 GPU 验收 | 暂缓，尚未运行 |

恢复 macOS 验收时，使用阶段 04 的 `STAR_TEST_METAL=ON` 配置和 `ctest --preset mac-dev -L metal`。新增的 `metal-modern-triangle` 要求 Metal 3 和 Tier 2 argument buffers。

当前表覆盖 MTLHeap 上的存储缓冲区，材质纹理和采样器索引仍待接入。Metal 档案在设备生命周期内缓存，跨进程持久化仍待实现。
