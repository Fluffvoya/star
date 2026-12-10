# M9 阶段 01–04 Linux Vulkan 与 Cook 验收

- 日期 2026-12-10，验收分支 `test/linux-acceptance`，基线 `8600518`。
- Arch Linux x64、GCC 16.2.1、CMake 4.5.1、Ninja、Development。
- NVIDIA GeForce RTX 5060 Laptop GPU，驱动 620.73.04。验证 Wayland 和 X11 Vulkan 路径。

| 检查 | 结果 |
| --- | --- |
| Wayland Development 回归 | CTest 26/26 通过，覆盖公共头、反射生成、独立游戏模块、编辑器热重载、精灵 Vulkan、Cook/Pak 与前向渲染 |
| X11 Vulkan 回归 | Vulkan 标签下 4/4 通过，覆盖普通及 Modern 三角形、前向场景和从 Pak 读取变体清单后的渲染 |
| Cook Linux 目标 | 生成 `Build/linux/Cooked/Game.pak`，场景校验失败时保留原产物，成功重烘焙后场景内容更新 |
| Pak 与变体预热 | 资产测试覆盖 zstd/LZ4、跨块读取、损坏诊断和补丁挂载。前向样例读入实际生成的 Pak 并生成 960×640 回读图像 |
| Wayland 编辑器启动 | `star-editor --frames=30 --validation` 在同一 GPU 呈现 30 帧，日志无验证错误 |

Cook 测试按宿主选择目标平台。Vulkan 三角形测试明确开启验证层及同步验证，Wayland 和 X11 的运行输出均无验证错误。
该轮回归使用默认功能配置，另开启 `STAR_TEST_VULKAN`。系统提供 Vulkan-Headers、volk 与 Slang，VMA 来自本地 vcpkg 安装目录。

```sh
cmake --preset linux-dev -B build/linux-acceptance -DSTAR_TEST_VULKAN=ON \
    -DCMAKE_PREFIX_PATH="$VCPKG_ROOT/installed/x64-linux"
cmake --build build/linux-acceptance
SDL_VIDEODRIVER=wayland VK_LAYER_VALIDATE_SYNC=1 STAR_TEST_REQUIRE_VULKAN=1 \
    STAR_TEST_VULKAN_VALIDATION=1 ctest --test-dir build/linux-acceptance --output-on-failure
SDL_VIDEODRIVER=x11 ctest --test-dir build/linux-acceptance -L '^vulkan$' --output-on-failure
```

本次通过 Development 工具生成 Shipping 目标资产。Shipping 可执行文件启动、包体布局、最低 glibc 环境和 macOS 仍待验收。
