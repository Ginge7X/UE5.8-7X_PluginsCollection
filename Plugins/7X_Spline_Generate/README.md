# 7X Spline Generate

`7X_Spline_Generate` 是 UE C++ 样条克隆插件。它沿开放或闭合样条按距离克隆多个模型插槽，每个插槽可独立设置间距、起止范围、朝向、缩放、偏移和随机参数。

## 主要功能

- 沿样条等距生成 Instanced Static Mesh。
- Static Mesh 与 Blueprint Actor 均可作为模型源。
- 默认样条为直线，模型无随机变换并按样条方向整齐排列。
- 每个模型插槽独立设置沿样条间距、起点偏移、终点内缩、跟随样条方向、反向、旋转、缩放、偏移。
- 每个插槽独立启用随机缩放、随机旋转、随机位置，并对每个实例单独抽取。
- 地面射线吸附、表面法线贴合和模型底部贴地默认关闭，可按需开启。
- 体积感知避让：使用模型旋转缩放后的实际占位半径，支持跨层和同一层内避让。
- 可引用场景 Actor 作为球状排除区域。
- 支持整体烘焙和拆分 Actor 两种静态网格输出。

## 安装与编译

1. 把 `7X_Spline_Generate` 整个文件夹复制到项目 `Plugins` 目录。
2. 使用项目原始 `.uproject`、Target 和 `Build.cs` 编译 Editor Target。
3. 在 Place Actors 中搜索 `7X 样条克隆生成器`。

详细步骤见 `Docs/7X_Spline_Generate_中文使用说明.txt`。
