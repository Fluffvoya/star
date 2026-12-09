# M9 阶段 02 后续 Cook 命令与首批资产转换

- 日期 2026-12-09
- 实现分支 `feat/m9-cook-assets`

开发工具构建提供 `star cook --project <file.starproject> --platform <windows|linux|macos> --config shipping`。命令从项目根规划可达资产，完成校验和转换后发布 `Build/<平台>/Cooked/`，包含 GUID 命名的二进制文件及记录类型、大小、依赖和未引用项的 `asset-registry.yaml`。重新烘焙使用暂存目录，输入校验失败时保留此前的输出。

首批转换接入场景、静态模型及可定位的模型子资产、纹理、音频、精灵图集和标准材质归档。场景从引擎内建组件提取显式资源引用，图集收集页面纹理，材质收集着色器和纹理。模型、纹理、音频和图集复用现有派生数据缓存，缓存键区分目标平台和 Cook 版本。

Windows x64 MinGW Development 下，EditorCore 公共头独立编译通过。CTest 的 `editor-tests`、`scene-tests`、`asset-pipeline-tests` 和 `cook-project-cli` 通过 4/4。用实际命令验证了首次产出、错误诊断、失败后保留旧产物及成功覆盖。Linux x64 和 macOS arm64 尚未验证。

端到端 Cook 仍待接入预制体、外部 glTF 资源、动画、瓦片地图、游戏自定义类型、着色器转换和各平台纹理格式。当前转换器遇到未支持的可达资产会中止。引用实际目标类型的核验与 Pak 发布留待后续阶段。
