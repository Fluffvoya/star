# M8 阶段 10 Linux 物理、动画与游戏 UI 验收

- 日期 2026-12-10，验收分支 `test/linux-acceptance`，基线 `8600518`。
- Arch Linux x64、GCC 16.2.1、Development、Wayland、Vulkan，NVIDIA GeForce RTX 5060 Laptop GPU（620.73.04）。
- 构建开启 Physics、CoACD、Skeletal Animation、Game UI 和 Vulkan 冒烟测试。完整 CTest 31/31 通过，无跳过。

## M6 物理、音频与 2D

| 检查 | 结果 |
| --- | --- |
| 物理、场景、资产与输入测试 | Box2D、Jolt、CoACD 烘焙、动作映射和模拟手柄测试通过 |
| 音频 | 离线混音、流式播放及默认设备测试通过 |
| Platformer | 脚本验证跳跃通关和地图重载，Vulkan 实机呈现 30 帧 |
| Push Boxes | 脚本验证物理与离线音效。Vulkan 实机呈现 240 帧，启动默认音频设备，播放 4 次音效，箱子抵达 `x=4.63762` |

实体手柄、瓦片及图集编辑面板交互和编辑器内凸包烘焙的 Linux 人工验收仍待进行。

## M8 动画与游戏 UI

| 检查 | 结果 |
| --- | --- |
| 动画与场景测试 | glTF、FBX 蒙皮导入和烘焙、精灵动画、骨骼采样、混合、遮罩及根位移通过 |
| UI 测试 | Yoga 布局、输入、HarfBuzz 排版、MSDF 与字形回退通过 |
| Signal Run | 脚本验证菜单交互、中文排版和 HUD。Vulkan 实机使用 Noto Sans CJK 呈现 360 帧，使用 `zh-CN` 并收集四个信标 |

三个窗口示例均开启 Khronos 验证层和同步验证，运行输出无验证错误。

```sh
cmake --preset linux-dev -B build/linux-acceptance \
    -DSTAR_BUILD_PHYSICS=ON -DSTAR_BUILD_COACD=ON -DSTAR_BUILD_SKELETAL_ANIMATION=ON \
    -DSTAR_BUILD_GAME_UI=ON -DSTAR_TEST_VULKAN=ON
cmake --build build/linux-acceptance
export SDL_VIDEODRIVER=wayland VK_LAYER_VALIDATE_SYNC=1
STAR_TEST_REQUIRE_VULKAN=1 STAR_TEST_VULKAN_VALIDATION=1 \
    ctest --test-dir build/linux-acceptance --output-on-failure
build/linux-acceptance/bin/star-platformer --frames=30 --validation
build/linux-acceptance/bin/star-push-boxes --demo --frames=240 --validation
build/linux-acceptance/bin/star-m8-showcase --demo --frames=360 --validation \
    --cjk-font="$(fc-match 'Noto Sans CJK SC' -f '%{file}')"
```

上述配置需能发现所启用模块的依赖。本次使用系统包与本地安装前缀，通过 `CMAKE_PREFIX_PATH` 提供额外依赖。
Vulkan 设备、X11 与 Cook 结果见 [Linux Vulkan 与 Cook 验收](../m9/06-linux-acceptance.md)。本轮使用 Development，macOS 和 Shipping 未验证。
