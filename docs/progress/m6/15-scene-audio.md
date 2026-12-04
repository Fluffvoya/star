# M6 阶段 15 场景音频播放

- 日期：2026-12-04
- 实现分支：`feat/m6-scene-audio`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，miniaudio 0.11.25

## 交付

- World 可启用默认设备或离线混音，并按 Guid 注册音频片段路径。活动的 `AudioSource` 支持随试玩启动、独立总线、音量、音高、循环和流式播放。
- 声源和一个活动监听器跟随世界变换。删除或停用声源、卸载场景及停止试玩会释放对应声音实例。缺失的片段返回可恢复错误。

## 验证

- `scene-tests` 覆盖缺失片段、注册后重试、流式循环播放、移动声源引起的左右声道变化及卸载后静音。
- `audio-tests` 和 `StarScenePublicHeadersCheck` 通过。

## 阶段边界

本阶段使用 Guid 对应本机文件路径，资产数据库与 VFS 尚待接入。默认设备的独立音频测试和示例结果见前序报告。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
