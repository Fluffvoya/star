# 跨平台依赖阶段 5 发布包与许可汇总

[打包入口及边界](../../architecture/dependency-bootstrap.md)。两款 Shipping 示例 ZIP 使用已安装 port 的 copyright、固定源码声明及校验过的 WinLibs 配套文本。修正旧树中 doctest 卸载记录误报。Push Boxes 提供 25 份第三方声明及 Star 许可。保留 Agility、GCC 和 winpthreads DLL，无 SDL3、xxHash 或 D3D12MA DLL。安装清单按候选组件汇总，不等于逐对象静态链接证明。

两包均通过 ZIP 摘要、逐文件哈希、玩法、默认 Vulkan、显式 D3D11、回退及缺 Pak 检查。Vulkan 使用 NVIDIA RTX 5060 Laptop，D3D11 Basic 使用 Intel UHD，D3D12 所需可采样渲染目标不可用。测试在本机清理进程 PATH 后运行，未签名、未在干净机器验证。tests/package_notices.cmake 的正常清单与缺失许可负例通过。macOS 仅登记签名前资源文件，系统和额外运行库再分发条件仍需发布复核。

环境为 Windows x64、MinGW 和 Ninja。未在 MSVC、Linux、macOS 实机验证。
