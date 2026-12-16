# M10 阶段 3 稳定化与 Windows 发布复验

2026-12-16，分支 `fix/m10-release-stability`。Windows x64，MinGW、CMake 和 Ninja。

## 交付

- D3D11 命令列表复用绑定组与常量存储，按偏移引用数据。交换链缓存后缓冲区及其视图，
  每次呈现仍使借出的句柄失效，调整大小前释放缓存。未测量帧率增益。
- RenderGraph 按能力生成与 pass 顺序对应的队列，Basic 将计算和拷贝排到图形队列。
  瞬态纹理沿用描述和生命周期匹配。需要计算的功能由调用者提供兼容实现，D3D11 不执行通用计算着色器。
- Push Boxes 使用 CPU 视锥剔除和推箱扬尘粒子，复用场景数组。Windows 原生示例构建解除对 Vulkan 运行库目标的依赖。
  启用 D3D12 的原生示例包携带 D3D12Core.dll，验收包同时收集 Agility、SDL3、xxHash 许可文件。
- 复现 [M9 的线程退出超时](../m9/30-windows-sample-kit.md)，第二次运行超时 30 秒。
  调度器现等待每个工作线程进入 workerLoop 后才对外可见。修改后 jobs-worker-count 连续 100 次通过。

## 复验记录

| 构建或产物 | 结果 |
| --- | --- |
| Development | 全量 CTest 31/31。首轮启动器缺开发 DLL，补入构建目录 bin 后全过 |
| Development 编辑器 | D3D11 Basic 120 帧，末帧 10 次 ImGui 绘制，截图哈希与阶段 2 相同 |
| 单体 Shipping | 两个应用回退、两项玩法、D3D11 和 Vulkan 像素测试共 6/6 |
| 全新 Shipping，关闭 D3D12 并禁用 volk 查找 | 默认启动时两个后端依次报告不可用，两款游戏实测 D3D11 Basic 各 12 帧，应用 CTest 2/2 |
| Push Boxes 自动演示 | D3D11 Basic 300 帧，箱子 x=4.63762，播放 4 次音效 |
| 两个独立 ZIP | 只保留系统 PATH，校验哈希、玩法、默认呈现、显式 Basic、自动回退、缺 Pak 均通过 |

[复验命令](../../windows-build.md#运行-m10-d3d11-basic)。本机 D3D11 使用 Intel UHD Graphics。
多后端 ZIP 中 D3D12 因不支持可采样渲染目标跳过，默认 Vulkan 使用 RTX 5060 Laptop GPU。
指定不存在的 Vulkan 驱动清单后两包均切换至 D3D11。初版 ZIP 漏带 Agility，修正后复验以上结果。

## 1.0 准备状态

[实施方案](../../architecture/implementation-plan.md#m10-d3d11-后端与稳定化)要求的 Windows 编辑器与两款 Shipping 示例
显式选择及自动回退已在本机通过。适用范围见[应用报告](02-basic-apps.md)。本轮没有发布版本或创建标签。
验收包未签名，干净 Windows 机器、MSVC、Linux、macOS 仍待实机验证。保留 M9 跨平台发布检查。
