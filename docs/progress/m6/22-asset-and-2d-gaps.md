# M6 阶段 22 资产与 2D 缺口补齐

- 日期：2026-12-04
- 实现分支：`feat/m6-asset-and-2d-gaps`
- 验证环境：Windows x64 MinGW-w64 16.2，Development，Box2D v3.1，miniaudio

## 交付

### 任务 1：音频剪辑资产（解除 M9 烘焙阻塞）

- 新增第四种资产类型 `AudioClipAsset`，保存编码字节、源格式以及采样率和声道数。二进制格式带 `STAU` 魔数和版本号，头部解析覆盖 RIFF/WAVE 的 `fmt ` 块、Ogg（Vorbis/Opus）、FLAC `STREAMINFO` 和 MP3 帧同步；容器无法识别时报错，元数据读不到时填 0 而不失败。
- `AudioEngine::playMemory` 通过 `ma_decoder_init_memory` 与 `ma_sound_init_from_data_source` 直接播放内存中的编码字节，保留原有的 `play(path)`。
- `AudioSource` 改为引用资产 Guid，`World::setAssetManager` 之后的场景加载会解析并预载全部音频剪辑；`World::registerAudioClip` 保留但标记 `[[deprecated]]`，只登记路径作为回退。
- 新增音频导入器与 DDC 缓存，缓存键包含源哈希、导入器版本、meta 与平台。

### 任务 2：瓦片地图碰撞体

- `renderer::solidTileContours` 从瓦片地图的 solid 标记生成合并后的链形边界：角点格点建立有向边，左转优先链接，共线折叠，Y 轴向上且第 0 行在顶部，轮廓闭合且逆时针，因此链法线背离实心区域。相邻实心格合并为水平或垂直段。
- `TilemapCollider2D` 组件（`tilemap`、`tile_size`、`one_way`）在 2D 物理步中从内容目录读取 `<guid>.tilemap` 及其内部引用的 tileset，生成 `physics2d::ChainCollider`。轮廓按瓦片单位缓存，组件瓦片尺寸与变换缩放各自生效。
- `physics2d::BodyDescriptor` 增加 `one_way`，通过 `b2World_SetPreSolveCallback` 判断流形法线方向，只在他体位于表面上方时求解接触。

### 任务 3：像素完美相机

- `renderer::pixelPerfectView` 把参考分辨率换算成整数倍放大与正交尺寸：世界范围恒为 `reference / pixels_per_unit`，投影宽高比固定为参考宽高比，剩余视口以黑边返回；窗口小于参考分辨率时不重采样画面而是让目标溢出。
- `renderer::orthographicView` 提供固定垂直范围、按视口宽高比展开的普通正交视图。
- `snapToPixelGrid` 把世界坐标吸附到渲染像素栅格，相机目标吸附后画面按整像素步进。
- 场景侧新增 `Camera2D` 与 `PixelPerfectCamera2D` 组件及 `resolveCamera2DView`，两者均注册反射，可被场景 YAML 保存与还原。

## 决策记录

- **2D 光照**：本轮不做，推迟到阶段 24 以后。§12.4 把 2D 光照列为可选特性，当前没有 2D 渲染管线可供叠加光照缓冲。
- **音频烘焙**：原样打包压缩文件。`AudioClipAsset` 只存编码字节，运行时交给 miniaudio 解码，DDC 命中时不必重新解码或转码，代价是运行时解码开销与无法在烘焙期统一采样率。
- **图集格式**：阶段 23 只做 `.atlas`（图集页 + 命名矩形表），`.sprite` 独立资产留到后续。本轮不改动资产类型。
- **资产类型扩展方式**：采用最小侵入加分支，而不是运行时解码器注册表。`AssetKind`、`DecodedAsset` concept、`AssetPayload` variant 与 `AssetHandle::get` 四处都是编译期扩展，新增一种资产类型只需改这四个点；运行时注册表会引入字符串查找、类型擦除和初始化顺序问题，而资产类型集合在链接期已确定，没有热插拔需求。

## 与任务描述的差异

- 本仓库快照中不存在 `SpriteRenderer2D`、`TilemapRenderer2D` 组件与 `buildSpriteScene`，只有 renderer 模块内的 `SpriteRenderer` 类、`SpriteMesh` 与 `SpriteStyle`。因此 `TilemapCollider2D` 的目录约定改为可配置目录（仿 `setConvexColliderDirectory` 的 `Scene::setTilemapDirectory`），而不是沿用不存在的场景构建函数。
- `docs/progress/m6/21-component-gap-closure.md` 不存在（目录内只有 01–20），格式参照 18、19 号报告。

## 验证

- `asset-tests`：音频剪辑的容器头解析、二进制往返，以及 `AssetManager` 以第四种资产类型加载。
- `audio-tests`：内存编码字节播放出非零 PCM。
- `scene-tests`：音频源从资产播放并随场景卸载停止；瓦片平台关卡生成链、角色站在瓦片地面上、实心与单向链的阻挡行为；像素完美相机的解析与 YAML 往返。
- `asset-pipeline-tests`：音频导入器保留编码字节、拒绝未知容器，以及按源哈希、meta 和平台命中缓存。
- `renderer-tests`：轮廓合并的包围盒、绕序与缩放；像素完美相机在 7 种窗口尺寸下的整数倍放大与整像素步进。
- 完整构建通过，`ctest` 23/23 全绿（9.87s）。

## 阶段边界

单向链只按流形法线方向判定，没有结合相对速度，高速穿过时仍可能出现短暂穿插。像素完美相机目前只提供视图参数与吸附工具，低分辨率目标与实际放大需要 2D 渲染管线接入后才能观察。Linux x64、macOS arm64 和 Windows MSVC 尚未验证。
