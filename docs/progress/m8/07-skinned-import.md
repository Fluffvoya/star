# M8 阶段 07 glTF、FBX 蒙皮模型导入

- 日期 2026-12-08
- 实现分支 `feat/m8-skeletal-import`

AssetPipeline 分别使用 fastgltf 和 ufbx 将选中的蒙皮网格、关节层级和动画烘焙为运行时数据。关节映射保留绑定所需的逆绑定矩阵。顶点合并同一关节的影响，保留权重最大的四项并量化，权重和保持为 255。运行时可加载带版本标识的蒙皮网格归档，并用采样姿态计算顶点和法线。

Windows x64 MinGW 上 Asset 与 AssetPipeline 公共头独立编译通过。`asset-tests`、`asset-pipeline-tests`、`animation-tests` 三项通过。glTF 和 FBX 的动画三角形各自经过文件解析、骨骼和片段烘焙、蒙皮网格归档往返及顶点变形，验证相同的位移结果。静态模型测试继续通过。

单个导入调用选择一个蒙皮网格。FBX 使用线性混合蒙皮，glTF 支持两组关节和权重属性。Linux x64 和 macOS arm64 尚未验证。
