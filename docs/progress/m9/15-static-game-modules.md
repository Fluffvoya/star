# Shipping 静态游戏模块

- 实现分支 `feat/m9-static-game-modules`

单体启动器使用 CMake 生成的静态模块注册表。用 `STAR_GAME_MODULE_PROJECT` 指定定义静态库目标的 CMake 工程，再用 `STAR_GAME_STATIC_MODULES` 提供 `target=descriptor_function` 对。模块入口返回现有的 `GameModuleDescriptor`。World 对静态和动态模块复用 ABI、注册和生命周期校验。

Cook 在开发环境加载项目 Modules 中的模块，校验游戏对象和自定义组件。烘焙模式保留作者配置的组件值，在启动后的游戏场景中执行对象初始化。

Windows x64 MinGW 的场景、编辑器、游戏模块和 Cook CLI 测试通过 4/4。用包含自定义 Actor 与 Score 组件的项目生成 Shipping ZIP，将其解压后在系统 PATH 下成功启动。发行包中的游戏模块已静态链接。
