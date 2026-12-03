# M6 阶段 03 音频设备与播放基础

- 日期：2026-12-03
- 实现分支：`feat/m6-audio-playback`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，共享引擎模块

## 交付

- `Star::Audio` 内部集成 [miniaudio 0.11.25](../../../engine/source/third-party/miniaudio/README.md)。`AudioEngine` 可启动默认设备或在无设备模式输出立体声 PCM，miniaudio 的分配通过 Audio 内存标签统计。
- 提供 Master、Music、Sfx、Voice、UI 总线及独立增益，支持本机文件解码、一次性播放、流式与循环播放。
- 监听器和声音位置驱动内置空间化器。停止实例或回收播放结束的实例会释放该实例的句柄，销毁引擎会依次清理声音、总线和设备。

## 验证

- 本机成功启动默认输出设备。离线模式通过 PCM 样本验证一次性播放、总线静音、流式播放、左右声道空间化以及资源清理。
- `audio-tests` 覆盖无法打开的文件、非法参数、过期的声音句柄和输出模式检查。`StarAudioPublicHeadersCheck` 通过独立编译。
- 本次完整构建后的 17 项 CTest 全部通过。当前配置未发现 libclang，因此未启用反射生成器测试。

## 阶段边界

场景音源与监听器组件、资产/VFS 流式读取、设备热插拔和最终 3D 示例待后续接入。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
