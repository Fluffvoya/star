# M9 阶段 11 Linux x64 发布验收

2026-12-17，分支 `chore/linux-validation`，基线 `ceb0aa0`。
Arch Linux x64，glibc 2.44，GCC 16.2.1，CMake 4.5.1，Ninja，
NVIDIA GeForce RTX 5060 Laptop GPU，驱动 620.85.02。桌面会话为 Wayland，
X11 经 XWayland 接入。原生 Xorg 会话未测。

**本机功能验收通过，发布兼容性未通过。** 两个归档的主程序都需要 GLIBC 2.43，
超过[最低目标](../../architecture/implementation-plan.md)的 glibc 2.35。当前产物仅供本机验证。

## 本机结果

[早期验收](06-linux-acceptance.md)覆盖了 Cook 和 Vulkan。本轮使用新目录、
系统包和本地 vcpkg 前缀构建默认 Development，并显式开启 Vulkan 测试。
另用 bootstrap 构建 Development full，覆盖物理、骨骼动画和游戏 UI。

```sh
dev=build/linux-validation
cmake --preset linux-dev -B "$dev" -DSTAR_TEST_VULKAN=ON \
    -DCMAKE_PREFIX_PATH="$VCPKG_ROOT/installed/x64-linux"
cmake --build "$dev"
```

沿用[构建指南](../../build.md#linux-x64)中括号内的桌面测试命令，保留上面的 dev 路径。

| 检查 | 结果 |
| --- | --- |
| 预设映射 | 12 组配置、构建和测试名称一致，仅检查映射 |
| 默认 Development，Wayland | CTest 31/31，无跳过，含反射增量生成、模块、Cook、Unix 崩溃报告和依赖检查 |
| 默认 Development，X11 | 6/6，无跳过，含 RHI、精灵、前向场景、Cook 后场景、普通和 Modern 三角形 |
| 编辑器 | 两条路径各 30 帧，Vulkan Modern，日志未见验证错误 |
| Development full | 依赖审计通过，CTest 33/33，包含三个示例自检、物理、UI 和输入/UI Cook |
| full 开启 Vulkan 专项 | Wayland 37/37、X11 6/6，无跳过。编辑器两边各 30 帧，Vulkan Modern |
| SDK 与模板 | 安装 SDK 后从 tests/fixtures/game-module 独立构建 5 个 .so。Starter 副本完成 Linux Shipping Cook，产出 Game.pak |
| 双示例验收脚本 | 本地构造的两种包体均覆盖正常流程、缺 Pak 诊断、哈希错误和错误后端 |
| Shipping game | 依赖审计通过，CTest 23/23，无跳过。两个 tar.gz 在 Wayland 和 X11 上均通过清单、玩法、Vulkan Modern 12 帧呈现和缺包检查 |
| Starter | star package 生成 Starter.tar.gz，解包运行 --verify 通过。安装目录改为只读后再启动，XDG_DATA_HOME/star-Starter 下生成日志并保留修改后的 Game.Quality |

### 双示例包体

Platformer 脚本到达终点并完成关卡读写。Push Boxes 自检中箱子到达 x=4.03846，
播放 4 次空间音效，PCM 峰值为 0.0625677。呈现时默认音频设备启动成功，未人工听测。
以下 SHA256 仅标识本轮本地归档。

| 归档 | SHA256 |
| --- | --- |
| star-platformer.tar.gz | `aa6f9c6ac21459179a42ee7a5eb7c094d50cb6150426401f3013137ae31dbfa6` |
| star-push-boxes.tar.gz | `cf4c670e5761afb546287499ebdf1904b58b66112e768636a3f1c1d53569a367` |

readelf 检查两个包的主程序和全部随包库。主程序 RUNPATH 仅为 `$ORIGIN/lib`，
需要 GLIBCXX_3.4.36 和 CXXABI_1.3.15，随包 libstdc++.so.6 提供这两个版本。
主程序的数学函数引用要求 GLIBC_2.43。随包 libstdc++.so.6、libgcc_s.so.1、
libatomic.so.1 各自最高需要 GLIBC_2.38、2.35、2.14。重建时需同时更换目标 sysroot 与编译器运行库。

## Linux 构建兼容性

本机编译 SDL3 的间接依赖 libxcrypt 4.4.36 时，crypt-gost-yescrypt.c 将 strchr 的
const 返回值赋给可写指针，触发 -Werror=discarded-qualifiers。切换 GNU C17 后仍可复现。
在 [vcpkg 清单](../../../vcpkg.json)锁定 4.5.2，保留现有 baseline。
该版本来自 [besser82/libxcrypt](https://github.com/besser82/libxcrypt/tree/v4.5.2)，
由固定的 vcpkg 端口校验源码，构建已通过。许可文件为 LICENSING 与 COPYING.LIB（LGPL-2.1-or-later）。

libsystemd 256.4 在生成 errno 表时重复初始化 EFSBADCRC 和 EFSCORRUPTED 对应项。
锁定 [systemd 260.2](https://github.com/systemd/systemd/tree/v260.2) 的 vcpkg 端口修订 1，
生成器会排除这两个别名。端口校验源码并安装 LICENSES/README.md 和 LICENSE.LGPL2.1。
两个版本覆盖仅影响实际解析到这些间接依赖的构建。随包清单列出已安装候选项，最终链接范围仍需复核。

SDL 3.2.4 在 PipeWire 1.6.12 头文件下调用 pw_node_enum_params 时传入不兼容的指针。
仅为 Linux 的 vcpkg 请求指定 [SDL 3.4.18](https://github.com/libsdl-org/SDL/tree/release-3.4.18) 下限，
本轮实际解析为 3.4.18，源码哈希和许可由端口校验与收集（Zlib、MIT、Apache-2.0、BSD-3-Clause）。
开发版选用系统 SDL 3.4.22。Shipping 配置日志确认 Wayland、X11、Vulkan 开启，
IBus 虽在请求列表中，实际未启用，输入法仍待安装开发包后重建实测。

Linux 发布构建关闭 volk 的额外 Vulkan SDK 探测，避免将系统 libvulkan.so 引入依赖审计。
保留 vcpkg 的 Vulkan-Headers 和 volk，运行时由 volk 加载驱动。离线重新配置 full 和系统包选择回归均通过。

## 发布前仍需核对

- [ ] 在固定容器构建 Shipping，记录镜像摘要、sysroot、工具链、提交、
  dependencies/versions.json 和两个归档的 SHA256。复核随包运行库许可和依赖参考清单。
- [ ] 解包后对主程序和 lib 下每个 ELF 执行 `readelf -d`、`readelf --version-info`。
  核对主程序搜索路径仅为 `$ORIGIN/lib`，没有开发机路径。逐库比对 GLIBC、GLIBCXX、CXXABI
  版本需求与目标系统或随包提供者，特别检查间接依赖。
- [ ] 在无源码、编译器和 vcpkg 的 glibc 2.35 环境复验同一批归档。按构建指南分别运行
  Wayland 和 X11 检查，记录实际显卡、驱动、音频输出和交互结果。开发机通过不能证明最低环境兼容。
- [ ] 在最低环境复核编辑器保存、模块重载和 Starter 打包启动，验证只读安装目录下的崩溃报告。
- [ ] 补齐 Debug minimal、Profile game 原生回归，归档失败与跳过项。M10 的 D3D11
  显式选择和自动回退仅在 Windows 验收。
