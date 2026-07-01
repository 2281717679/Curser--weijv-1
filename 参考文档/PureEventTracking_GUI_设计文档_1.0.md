# Pure Event Tracking GUI 设计文档 1.0

> **版本**: 1.4（设计定稿）  
> **日期**: 2026-06-30  
> **更新**: 1.4 — 参数栏精简为 4 组共 30 项，无预设/底栏按钮；1.3 Live/中文/路径  
> **状态**: ✅ **设计阶段结束**，可进入 Phase 1 实现  
> **目标项目**: `F:\Curser-weijv-1\Cursor\pure_event_tracking\cpp`  
> **参考实现**: `F:\Curser-weijv-1\CMaxTracker` (CMaxTracker_GUI)  
> **核心算法**: 时间表面 + Harris/KLT 特征跟踪（非 CMax）

---

## 一、项目背景总结

### 1.1 业务场景

本项目使用 **DVS 事件相机 + 微距镜头**，观察贴有黑白标签花纹的目标物表面。当目标发生微米级平移或微振动时，边缘亮度变化产生异步事件流。系统需实时提取：

- 特征点运动轨迹（2D）
- 瞬时速度（vx, vy, 合速度）
- 累积位移（μm 或 px）
- 录制结束后的高级统计分析（低频振动、启停峰值等）

### 1.2 项目演进脉络

| 阶段 | 路径 | 算法 | 界面 | 状态 |
|------|------|------|------|------|
| v1.0 | 早期 SAE 方案 | SAE 平面拟合 + 事件簇质心 | 命令行 / OpenCV 多窗口 | 已废弃 |
| CMax 分支 | `CMaxTracker/` | Contrast Maximization | **ImGui 单窗口 5 画面 + 参数面板** | ✅ 完成 |
| 当前 Cursor | `Cursor/pure_event_tracking/cpp/` | 时间表面 + Harris/KLT + SG 平滑 | OpenCV `highgui` 3 个独立窗口 | ⚠️ 缺统一 GUI |

### 1.3 参考文档要点

| 文档 | 核心内容 |
|------|----------|
| `开发参考文档 2.0.md` | CMax 算法原理、系统架构、模块划分 |
| `Contrast_Maximization_开发文档_3.0.md` | GUI 单窗口布局、Workflow、ImGui 技术选型 |
| `开发进度总结_2.0.md` | CMaxTracker 5 画面布局、参数默认值、CSV 格式 |
| `event_tracking_technical_doc.md` | Cursor 当前 KLT Pipeline、Bias/ROI/ETF 配置 |

### 1.4 镜头与传感器参数（共用）

| 参数 | 值 |
|------|-----|
| 传感器分辨率 | 1280 × 720 px |
| 像素尺寸 | 4.86 μm |
| 镜头焦距 | 63.33 mm |
| 空间分辨率（标定参考） | ~5.9 μm/px |
| 当前 Cursor 默认标定 | **0.86 μm/px**（已确认正式默认值） |

### 1.5 已确认决策（2026-06-30）

| 项 | 决定 |
|----|------|
| **Phase 1 范围** | **仅 Live 实时相机**；Offline `.raw` 回放推迟 Phase 2 |
| **标定系数** | `scale_um_per_px = 0.86`（正式默认，写入预设与参数栏） |
| **界面语言** | **Phase 1 即中文**（参数组、按钮、状态栏、图表标题） |
| **编码策略** | 见 [§3.4 中文界面与编译编码](#34-中文界面与编译编码) |
| **依赖路径** | 见 [§1.6 开发与依赖路径](#16-开发与依赖路径) |
| **ROI 默认** | **居中半幅**：1280×720 下 `x=320, y=180, w=640, h=360` |
| **参数栏范围** | **仅 4 组可调**（相机 / 时间表面 / KLT / 运动分析，共 30 项） |
| **不提供 GUI 的参数** | 显示布局、后处理分析、预设保存/加载 — **全部写死默认值** |
| **参数栏操作按钮** | **无**（不设 Apply / Save Preset 等；见 §4.3 生效规则） |

### 1.6 开发与依赖路径

> 来源：`参考文档/资料链接地址和注意事项.md`

| 资源 | 路径 |
|------|------|
| Visual Studio 2022 | `F:\RuanJian\Visual Studio` |
| Dvsense SDK | `F:\Curser-weijv-1\DvsenseDriver` |
| OpenCV | `F:\Curser-weijv-1\opencv` |
| Ceres（CMax 用，本 GUI 不需要） | `F:\RuanJian\Visual Studio\vcpkg\ceres-solver-master` |
| 参考测试 `.raw`（Phase 2） | `F:\Curser-weijv-1\参考文档\ffffffffffffffd0_20260528_152616.raw` |
| 参考论文 | `F:\Curser-weijv-1\参考文档\CVPR18_Gallego.pdf` |
| DVS 手册 | https://sdk.dvsense.com/zh/html/cal_opt_param.html |

**CMake 建议默认值**（`pure_event_tracking/cpp/CMakeLists.txt` 实现时更新）：

```cmake
set(OPENCV_DIR    "F:/Curser-weijv-1/opencv"           CACHE PATH "...")
set(DVSENSE_ROOT  "F:/Curser-weijv-1/DvsenseDriver"   CACHE PATH "...")
```

OpenCV 库文件通常在 `opencv/x64/vc17/lib`（与现有 `opencv_world480.lib` 命名一致，以实际目录为准）。

### 1.7 业务标定参考

| 项 | 值 | 说明 |
|----|-----|------|
| Y 轴抬升实测 | ~26.68 μm | 可用于后期校验 GUI 输出 |
| 空间分辨率（镜头） | 0.0059 mm/px | 与 `scale_um_per_px` 独立，标定在 GUI 可调 |

## 二、现状对比分析

### 2.1 CMaxTracker GUI（目标参照）

```
┌─────────────────────────────────────────────────────────────┐
│  MenuBar: File | Tools | Help                               │
├─────────────────────────────────────────────────────────────┤
│  Toolbar: [Open] [▶][⏸][⏹] [Params] [Export] ...          │
├──────────────┬──────────────┬───────────────────────────────┤
│ 1.Raw Events │ 3.Trajectory │ 2.Processed IWE              │
├──────────────┼──────────────┼───────────────────────────────┤
│ 4.X Disp     │  (可扩展)    │ 5.Y Disp                      │
├─────────────────────────────────────────────────────────────┤
│  Playback Bar: [⏮][◀][▶/⏸][▶▶] ────●──── [时间]           │
├─────────────────────────────────────────────────────────────┤
│  Status Bar: 文件 | 进度 | 批次 | 处理耗时 | 当前时间        │
└─────────────────────────────────────────────────────────────┘
         + 独立 Parameters 浮窗（引擎/模式/搜索范围/滤波等）
```

**特点**：
- Dear ImGui + OpenGL 2，Win32 原生窗口
- 离线 `.raw` 文件 → 后台线程批处理 → 回放浏览
- 所有参数可在 GUI 中调整，支持「Apply & Reprocess」
- OpenGL 纹理渲染 OpenCV 图像，5 画面统一布局

### 2.2 Cursor 当前实现

```
main.cpp
  ├── DvsCameraDriver      实时相机采集 + 录制 .raw
  ├── MotionAnalyzer       事件累积 → 时间表面 → KLT → 位移积分
  ├── RealtimeVisualizer   OpenCV 3 个 namedWindow
  └── runPostAnalysis      停止后离线统计分析
```

**当前 3 窗口**（`visualizer.cpp`）：

| 窗口名 | 内容 |
|--------|------|
| `Event Frame + Features` | 时间表面 + 绿色特征点 |
| `Trajectory (X-Y)` | 2D 位移轨迹（μm） |
| `Velocity Components (v/vx/vy)` | 三子图速度-时间曲线 |

**当前参数入口**（仅命令行）：

```text
pure_event_track [scale_um_per_px] [out_dir] [roi_x roi_y roi_w roi_h]
```

硬编码于 `main.cpp` 的参数：`configureBias(35,35,40,20)`、默认居中 ROI、ETF threshold=5、`smooth_window=5`、处理帧率 ~333Hz。

### 2.3 核心差异

| 维度 | CMaxTracker | Cursor (当前) |
|------|-------------|---------------|
| 算法 | CMax 批处理优化 | KLT 实时帧跟踪 |
| 数据源 | 离线 .raw 回放 | 实时相机流 |
| GUI 框架 | ImGui + OpenGL | OpenCV highgui |
| 窗口 | 单窗口 5 分区 | 3 个独立浮动窗口 |
| 参数 | GUI 全可调 | 命令行 + 硬编码 |
| 回放 | 时间轴 scrubbing | 无（仅实时） |
| 导出 | CSV / .cmax | CSV + PNG + post_analysis |

### 2.4 改造目标

> **将 Cursor 程序做成与 CMaxTracker 一致的使用体验**：单窗口集中显示所有视图，GUI 可调全部参数，保留实时采集能力，并可选支持离线 `.raw` 回放。  
> **布局差异**：Pure Event Tracking 采用 **左参数栏 + 中图像（2） + 右图表（3）** 三列布局，而非 CMaxTracker 的 3×2 网格 + 浮窗参数。

---

## 三、总体设计方案

### 3.1 设计原则

1. **UI 范式对齐 CMaxTracker 并增强**：MenuBar + Toolbar + 主显示区 + 控制条 + StatusBar；**最左侧固定参数栏**（非浮窗），中间图像区、右侧图表区
2. **算法层零改动优先**：`MotionAnalyzer`、`FeatureTracker`、`post_analysis` 逻辑保持不变，仅增加参数 setter 与解耦
3. **复用 CMaxTracker 基础设施**：ImGui 源码、`GLTexture` 辅助类、Win32 窗口框架
4. **Phase 1 仅 Live**：实时相机为主；Offline（`.raw` 回放）明确为 Phase 2
5. **实时参数 vs 重启参数**：相机 Bias/ROI 变更需重启流；跟踪/可视化参数可热更新

### 3.2 技术栈

| 组件 | 选型 | 说明 |
|------|------|------|
| GUI | Dear ImGui | 从 `CMaxTracker/third_party/imgui/` 复制或 git submodule |
| 渲染 | OpenGL 2 + ImGui_ImplOpenGL2 | 与 CMaxTracker 一致，避免 GL3 兼容性风险 |
| 窗口 | Win32 API | 与 CMaxTracker 相同 |
| 图像 | OpenCV Mat → GL Texture | 复用 `GLTexture` 类 |
| 构建 | CMake 新 target `pure_event_track_gui` | 保留原 CLI 可执行文件 |

### 3.4 中文界面与编译编码

Phase 1 全部用户可见文案使用简体中文，避免 CMaxTracker 时期的英文标签。

#### 文案范围（中文）

| 区域 | 示例 |
|------|------|
| 窗口标题 | `纯事件跟踪 - KLT 运动分析` |
| 参数栏分组 | 相机 / 时间表面 / 特征跟踪 / 运动分析 / 显示 / 后处理 |
| 工具栏 | 开始 / 停止 / 录制 / 参数 / 导出 / （Open RAW 隐藏） |
| 视图标题 | 事件画面 / 运动轨迹 / 速度-时间 / X位移-时间 / Y位移-时间 |
| 状态栏 | 相机 / ROI / 标定 / 帧率 / 跟踪状态 |

#### 防止乱码（MSVC + ImGui + Win32）

| 措施 | 说明 |
|------|------|
| **源文件编码** | 所有含中文的 `.cpp/.h` 保存为 **UTF-8** |
| **编译选项** | `CMakeLists.txt` 对 GUI target 添加：`/utf-8`（`target_compile_options(... PRIVATE /utf-8)`） |
| **Win32 窗口** | 窗口类名/标题用 `CreateWindowW` + `L"..."` 宽字符，或 UTF-8 转 UTF-16 |
| **ImGui 字体** | 启动时加载系统中文字体，例如：<br>`C:/Windows/Fonts/msyh.ttc`（微软雅黑）<br>或 `simhei.ttf`（黑体）<br>使用 `io.Fonts->AddFontFromFileTTF(..., 16.0f, nullptr, io.Fonts->GetGlyphRangesChineseFull())` |
| **Merge 图标字体** | 若需图标，在默认字体之上 `MergeMode` 合并，避免中文缺字 |
| **控制台日志** | 可选：`SetConsoleOutputCP(65001)`；GUI 版可少依赖控制台 |
| **C4819 警告** | `/utf-8` 可消除大部分「代码页 936」警告；仍警告的文件改 UTF-8 BOM 或移中文到资源表 |

#### 实现检查清单

- [ ] GUI target 启用 `/utf-8`
- [ ] ImGui 加载 `GetGlyphRangesChineseFull()`
- [ ] 图表内文字（`plot_renderer`）与 ImGui 使用同一中文字体或 OpenCV 改绘为英文轴标 + 中文标题二选一（**推荐轴标用中文需统一 font**；OpenCV `putText` 不支持中文 → **图表标题在 ImGui 窗口 Title 显示中文，曲线轴标保留英文单位 `μm`、`μm/s`、`s`**，与现 CLI 一致）

> **说明**：OpenCV `putText` 无法直接渲染中文。R1/R2/R3 图表内轴标签建议保持 **英文单位**（`μm`、`μm/s`、`Time (s)`），**ImGui 窗口标题用中文**；若必须图表内中文，需改用 ImGui DrawList 绑图或预渲染中文到纹理（Phase 1 不采用，降低复杂度）。

### 3.3 软件架构

```
┌─────────────────────────────────────────────────────────────────┐
│                    PureEventTrackingGUI (main_gui.cpp)           │
├─────────────────────────────────────────────────────────────────┤
│  GUI Layer (ImGui)                                               │
│  ┌──────────┐ ┌────────────┐ ┌─────────────────────────┐            │
│  │ MenuBar  │ │ Toolbar    │ │ MainDisplay             │            │
│  │ StatusBar│ │ PlaybackBar│ │ P | L1+L2 | R1~R3      │            │
│  └──────────┘ └────────────┘ └─────────────────────────┘            │
│  Render Layer ▼                                                  │
│  ┌──────────────────────────────────────────────────────────┐   │
│  │ GLTextureManager + PlotRenderer (从 visualizer 迁移绘图)   │   │
│  └──────────────────────────────────────────────────────────┘   │
├─────────────────────────────────────────────────────────────────┤
│  Application Layer                                               │
│  ┌─────────────┐  ┌──────────────────┐  ┌───────────────────┐  │
│  │ AppState    │  │ SessionController │  │ ParamsStore       │  │
│  │ LIVE/OFFLINE│  │ start/stop/record │  │ load/save/apply   │  │
│  └─────────────┘  └────────┬─────────┘  └───────────────────┘  │
│                            │                                     │
│  Core (现有模块，轻微扩展)  ▼                                     │
│  ┌──────────────┐ ┌─────────────────┐ ┌─────────────────────┐  │
│  │DvsCameraDriver│ │ MotionAnalyzer  │ │ post_analysis       │  │
│  └──────────────┘ └─────────────────┘ └─────────────────────┘  │
└─────────────────────────────────────────────────────────────────┘
```

---

## 四、界面布局设计

### 4.1 整体布局（参数栏 + 图像区 + 图表区）

主窗口自左向右 **三列**：

| 列 | 代号 | 宽度 | 内容 |
|----|------|------|------|
| **最左** | **P** | 固定 ~320 px（可折叠） | 参数设置区，垂直滚动 |
| **中间** | **L1 / L2** | 剩余宽度 × 42% | 相机图像 + 位移轨迹（上下 2 格） |
| **最右** | **R1 / R2 / R3** | 剩余宽度 × 58% | 速度、X/Y 位移图表（上下 3 格） |

```
┌──────────────────────────────────────────────────────────────────────────────────┐
│ 文件 | 视图 | 工具 | 帮助                                                        │
├──────────────────────────────────────────────────────────────────────────────────┤
│ [开始] [停止] [录制] [参数] [导出]   （Phase 1 无「打开 RAW」）                    │
├──────────────┬─────────────────────────┬───────────────────────────────────────────┤
│  P 参数栏    │    中间 · 图像区         │         右侧 · 数据图表区                  │
│  ~320px      │    (~42% 剩余宽)        │         (~58% 剩余宽)                     │
│  可垂直滚动  │                         │                                           │
├──────────────┤                         ├───────────────────────────────────────────┤
│ ▼ Camera     │  L1. Event Frame        │  R1. Velocity vs Time                     │
│   Bias/ROI   │      + Features         │      (v / vx / vy)                        │
│ ▼ Time Surf. │      时间表面+特征点     │      高度 ≈ 图表区 36%                    │
│ ▼ KLT        │      高度 ≈ 50%         ├───────────────────────────────────────────┤
│ ▼ Analysis   ├─────────────────────────┤  R2. X Displacement vs Time               │
│ ▼ Display    │  L2. Trajectory (X-Y)   │      X 累积位移 - 时间                    │
│ ▼ Post       │      2D 轨迹 (μm)       │      高度 ≈ 图表区 32%                    │
│              │      高度 ≈ 50%         ├───────────────────────────────────────────┤
│ ───────────  │                         │  R3. Y Displacement vs Time               │
│ [Apply Live] │                         │      Y 累积位移 - 时间                    │
│ [Apply Cam]  │                         │      高度 ≈ 图表区 32%                    │
│ [Save/Load]  │                         │                                           │
├──────────────┴─────────────────────────┴───────────────────────────────────────────┤
│ LIVE: elapsed 00:01:23 | events=12345 | rate=45/ms | features=28                  │
├──────────────────────────────────────────────────────────────────────────────────┤
│ Camera: OK | ROI: 640×360 | Scale: 0.86 μm/px | FPS: 60                           │
└──────────────────────────────────────────────────────────────────────────────────┘
```

#### 视图分区（L / R）

| 区域 | 编号 | 标题（中文） | 内容 | 数据来源 |
|------|------|-------------|------|----------|
| **中·上** | L1 | 事件画面 | 时间表面 + KLT 特征点；叠加 tracking / overspeed | `getDebugFrame()` |
| **中·下** | L2 | 运动轨迹 | 2D 位移轨迹，等比例，起止点标记 | `MotionSample.x_um, y_um` |
| **右·上** | R1 | 速度-时间 | v / vx / vy 三子图 | `MotionSample` 速度字段 |
| **右·中** | R2 | X位移-时间 | X 累积位移-时间 | `MotionSample.x_um` |
| **右·下** | R3 | Y位移-时间 | Y 累积位移-时间 | `MotionSample.y_um` |

> **设计意图**：**P 列**随时改参数；**中间**看现场与轨迹；**右侧**看数值曲线。参数不再使用浮窗，避免遮挡图像。

#### 布局几何（`renderMainDisplay()` 参考）

```cpp
// 可用区域 = 窗口 - MenuBar - Toolbar - PlaybackBar - StatusBar
const float gap = 4.0f;
const float params_w = params_sidebar_visible_ ? params_sidebar_width_px_ : 0.0f;

// 扣除参数栏后的显示区
float content_x = gap + params_w + (params_w > 0 ? gap : 0);
float content_w = display_width - content_x - gap;

float image_w  = content_w * image_panel_ratio_;   // 默认 0.42
float chart_w  = content_w - image_w - gap;
float row_gap  = 4.0f;

// 中间列：L1 / L2 上下均分
float image_row_h = (display_height - row_gap) / 2.0f;

// 右侧列：R1 略高，R2/R3 均分剩余
float r1_h = display_height * 0.36f;
float r2_h = (display_height - r1_h - row_gap * 2) / 2.0f;
float r3_h = r2_h;

// P:  (gap, top_y),                           size (params_w, display_height)  // Child窗口+Scroll
// L1: (content_x, top_y),                     size (image_w, image_row_h)
// L2: (content_x, top_y + image_row_h + gap), size (image_w, image_row_h)
// R1: (content_x + image_w + gap, top_y),                    size (chart_w, r1_h)
// R2: (content_x + image_w + gap, top_y + r1_h + gap),       size (chart_w, r2_h)
// R3: (content_x + image_w + gap, top_y + r1_h + r2_h + gap*2), size (chart_w, r3_h)
```

| 可调项 | 固定值 | 说明 |
|--------|--------|------|
| 参数栏宽度 | 320 px | 不提供 UI 调整 |
| 图像区宽度比 | 0.42 | 写死在代码 |

### 4.2 工具栏功能

| 按钮 | Live 模式（Phase 1） |
|------|---------------------|
| 开始 | 打开相机并开始跟踪 |
| 停止 | 停止流、保存 CSV/PNG、运行 post_analysis |
| 录制 | 切换 `.raw` 录制 |
| 参数 | 显示/隐藏左侧参数栏 |
| 导出 | 导出当前 CSV |
| ~~打开 RAW~~ | **Phase 1 不提供**（Phase 2 启用） |

### 4.3 左侧参数栏（Parameters Sidebar）

参数栏 **P** 为 MainDisplay 最左列的固定 ImGui 子窗口，始终与图像/图表同屏显示（非浮窗、非模态对话框）。

#### 交互规范

| 特性 | 说明 |
|------|------|
| 位置 | 主窗口最左列，全高（Toolbar 下方至 PlaybackBar 上方） |
| 滚动 | `ImGuiWindowFlags_AlwaysVerticalScrollbar`，内容超出时可滚动 |
| 分组 | 使用 `CollapsingHeader` 折叠组（默认展开「相机」「运动分析」） |
| 底栏 | **无**操作按钮区 |
| 折叠 | Toolbar「参数」或 `Ctrl+P` 隐藏参数栏，图像+图表区自动扩宽 |
| 宽度 | 固定 **320 px**（写死在代码，不提供 UI 调整） |

#### 可调参数（仅以下 4 组）

##### 组 1：相机

| 参数 | 中文标签 | 类型 | 默认值 | 说明 |
|------|----------|------|--------|------|
| `bias_diff_on` | ON 对比度 | int | 35 | |
| `bias_diff_off` | OFF 对比度 | int | 35 | |
| `bias_hpf` | 高通滤波 | int | 40 | |
| `bias_refr` | 不应期 | int | 20 | |
| `roi_x` | ROI X | int | 320 | 居中半幅 |
| `roi_y` | ROI Y | int | 180 | 居中半幅 |
| `roi_w` | ROI 宽 | int | 640 | 传感器宽 1/2 |
| `roi_h` | ROI 高 | int | 360 | 传感器高 1/2 |
| `etf_enable` | 拖尾滤波 | bool | true | |
| `etf_threshold_ms` | 拖尾窗口(ms) | int | 5 | |
| `output_dir` | 输出目录 | string | `./results` | 录制与导出路径 |

##### 组 2：时间表面

| 参数 | 中文标签 | 类型 | 默认值 | 说明 |
|------|----------|------|--------|------|
| `timesurface_tau_us` | 衰减 τ (μs) | double | 20000 | |
| `process_interval_ms` | 处理间隔 (ms) | int | 3 | ~333 Hz |
| `gaussian_blur_ksize` | 模糊核 | int | 3 | 奇数 |

##### 组 3：特征跟踪 (KLT)

| 参数 | 中文标签 | 类型 | 默认值 | 说明 |
|------|----------|------|--------|------|
| `max_corners` | 最大角点数 | int | 40 | |
| `lk_window` | LK 窗口 | int | 71 | px |
| `min_features` | 最少特征数 | int | 6 | |
| `redetect_features` | 重检测阈值 | int | 12 | |
| `quality_level` | 角点质量 | float | 0.05 | 与现代码一致 |
| `min_distance` | 角点间距 | float | 8 | px，与现代码一致 |

##### 组 4：运动分析

| 参数 | 中文标签 | 类型 | 默认值 | 说明 |
|------|----------|------|--------|------|
| `scale_um_per_px` | 标定 (μm/px) | float | **0.86** | 已确认 |
| `smooth_window` | 速度平滑窗 | int | 5 | 帧 |
| `overspeed_warn_px` | 超速阈值 | float | 40 | px |
| `frame_disp_deadband_px` | 位移死区 | float | 0.15 | px |
| `max_frame_step_px` | 跳变拒绝 | float | 50 | px |
| `speed_deadband_um_s` | 速度死区 | float | 4.0 | μm/s |
| `zupt_event_rate` | ZUPT 事件率 | float | 3.0 | /ms |
| `zupt_speed` | ZUPT 速度 | float | 3.0 | μm/s |
| `zupt_features` | ZUPT 特征数 | int | 8 | |
| `zupt_consecutive` | ZUPT 确认帧 | int | 3 | |

**合计：30 项可调参数。**

#### 参数生效规则（无 Apply 按钮）

| 分组 | 生效时机 |
|------|----------|
| 组 1 相机 | 点击工具栏 **「开始」** 时一次性应用；运行中修改无效并提示「请先停止」 |
| 组 2 时间表面 | 控件失焦或数值变更后 **即时热更新** |
| 组 3 KLT | 变更后即时生效，**自动重置特征点** |
| 组 4 运动分析 | 变更后 **即时热更新** |

#### 写死默认值（不出现在参数栏）

**显示 / 布局**

| 项 | 固定值 |
|----|--------|
| 参数栏宽度 | 320 px |
| 图像区宽度比 | 0.42 |
| 显示特征点 | true |
| 轨迹等比例 | true |
| 图表刷新 | 33 ms |
| 自动存 PNG | 0（关闭） |
| 主题 | Dark |

**后处理分析**（Stop 时自动执行，参数不可调）

| 项 | 固定值 |
|----|--------|
| `auto_run_post_analysis` | true |
| `peak_speed_threshold_um_s` | 30 |
| `low_speed_threshold_um_s` | 10 |

**不提供**：JSON 预设保存/加载、恢复默认、Apply Live/Camera 底栏按钮。

实现要点：整栏为一个可滚动 `ImGui::BeginChild`；无底部 sticky 区域。

---

## 五、核心模块改造计划

### 5.1 新增文件

```
Cursor/pure_event_tracking/cpp/
├── src/
│   ├── main_gui.cpp              # GUI 主程序（新建）
│   ├── gui_app.cpp               # PureEventGUIApp（含 renderParamsSidebar）
│   ├── gl_texture.h              # 从 CMaxTracker 复制 GLTexture
│   └── plot_renderer.cpp         # 从 visualizer.cpp 提取绑图逻辑
├── include/
│   ├── gui_app.h
│   ├── app_params.h              # 统一参数结构体
│   └── plot_renderer.h
├── third_party/
│   └── imgui/                    # 复制自 CMaxTracker
└── presets/                      # （可选，Phase 1 不做用户预设）
```

### 5.2 现有模块改动（最小化）

#### `motion_analyzer.h / .cpp`

```cpp
// 新增：参数结构体与 setter
struct AnalyzerParams { /* 见 Tab 2-4 */ };
void setParams(const AnalyzerParams& p);
AnalyzerParams params() const;

// 新增：获取纯时间表面（不含特征点）
bool getTimeSurfaceFrame(cv::Mat& out) const;
```

将现有 `constexpr` 死区/ZUPT 常量改为可配置成员变量（保留相同默认值）。

#### `feature_tracker.h / .cpp`

```cpp
struct TrackerParams { /* 见 Tab 3 */ };
void setParams(const TrackerParams& p);
```

#### `sdk_wrapper.h / .cpp`

无需结构性改动；GUI 层调用现有 `configureBias/ROI/ETF` 接口。

#### `visualizer.h / .cpp`

- **保留**原 `RealtimeVisualizer` 供 CLI 版 `main.cpp` 使用
- **提取**绑图逻辑到 `PlotRenderer`：
  - `drawTrajectory()` → L2
  - `drawVT()` → R1（速度三子图）
  - `drawDisplacementX()` / `drawDisplacementY()` → R2 / R3（新增，样式与 R1 一致）

#### `CMakeLists.txt`

```cmake
# 新增 GUI target
add_executable(pure_event_track_gui
    src/main_gui.cpp
    src/gui_app.cpp          # 若拆分
    src/plot_renderer.cpp
    third_party/imgui/*.cpp
    # ... 共享 core sources ...
)
target_link_libraries(pure_event_track_gui PRIVATE opengl32)
```

### 5.3 主循环设计（Live 模式）

```cpp
while (running) {
    pollWin32Messages();

    // 1. 相机回调线程持续 addEvents()
    // 2. 按 process_interval_ms 调用 analyzer.processFrame()
    if (elapsed >= params.process_interval_ms) {
        analyzer.processFrame();
    }

    // 3. 拉取快照
    auto samples = analyzer.snapshot();
    auto status  = analyzer.status();

    // 4. 更新 OpenGL 纹理（L1/L2 图像 + R1/R2/R3 图表，共 5 路）
    updateTextures(samples, status);

    // 5. ImGui 渲染
    renderUI();

    swapBuffers();
    sleep(16ms);  // ~60 FPS UI
}
```

### 5.4 停止流程

```
用户点击 Stop
  → camera.stopStreaming()
  → camera.stopRecording()
  → analyzer.saveCSV(out_dir + "/motion_data.csv")
  → plot_renderer.saveFinalPlots(prefix)
  → 若 auto_run_post_analysis: runPostAnalysis(...)
  → 状态栏显示 "Session saved"
  → 可选：切换到 Offline 回放模式浏览本次录制
```

---

## 六、Offline 回放模式（Phase 2）

Cursor 当前无 `.raw` 离线处理。Phase 2 可参照 CMaxTracker：

1. 使用 `DvsenseDriver::DvsFileReader` 读取 `.raw`
2. 按时间窗口重放事件 → 调用同一 `MotionAnalyzer` pipeline
3. 生成 `std::vector<MotionSample>` 历史缓冲
4. 启用 PlaybackBar：scrubbing、倍速、循环

**与 CMaxTracker 的区别**：离线回放仍走 KLT 管线，而非 CMax 批处理；UI 布局保持一致，仅 Toolbar 与 StatusBar 文案不同。

---

## 七、数据流与线程模型

```
┌──────────────┐     addEvents()      ┌─────────────────┐
│ SDK Callback │ ──────────────────► │ MotionAnalyzer  │
│   (相机线程)  │                     │  accum_mutex_   │
└──────────────┘                     └────────┬────────┘
                                              │
┌──────────────┐   processFrame()            │
│  GUI 主线程   │ ◄───────────────────────────┘
│  ~60 FPS     │
│              │   snapshot() / getDebugFrame()
│              │ ──► PlotRenderer ──► GLTexture[L1,L2,R1,R2,R3]
│              │ ──► ImGui::Image()
└──────────────┘
```

- **不加锁扩展**：沿用现有 `accum_mutex_` + `hist_mutex_` 双锁设计
- **Offline 处理线程**（Phase 2）：独立 `std::thread` 读文件 + 批处理，通过 `std::atomic` 进度与 `mutex` 结果缓冲，模式同 CMaxTracker

---

## 八、内部默认配置（无用户预设 UI）

Phase 1 **不提供** JSON 预设保存/加载。所有默认值在 `app_params.h` 常量或构造时写死；Stop 后输出路径由 `output_dir` 控制。

### 8.1 会话输出（与现 CLI 一致）

| 文件 | 说明 |
|------|------|
| `results/recording.raw` | DVS 原始录制 |
| `results/motion_data.csv` | 时间序列 |
| `results/motion_data_trajectory.png` | 轨迹图 |
| `results/motion_data_vt_curve.png` | 速度曲线 |
| `results/analysis_data.txt` | post_analysis 文本报告 |

---

## 九、实施计划

### Phase 1 — GUI 骨架 + Live 模式（优先级：高，约 3–5 天）

| 步骤 | 任务 | 产出 |
|------|------|------|
| 1.1 | 复制 ImGui + GLTexture，新建 `main_gui.cpp` 空壳 | 可编译空窗口 |
| 1.2 | 实现 P + L1/L2 + R1~R3 三列布局 + StatusBar/Toolbar | 参数栏 + 五视图 |
| 1.3 | 集成 Live 主循环，接入 MotionAnalyzer | 实时显示 + 参数栏联动 |
| 1.4 | 左侧参数栏 4 组共 30 项（中文标签） | 可调参数完整 |
| 1.5 | 中文 ImGui 字体 + `/utf-8` | 无乱码 |
| 1.6 | 开始/停止/录制/导出 Live 流程 | 完整工作流 |
| 1.7 | 更新 CMake 本机路径 | 可编译运行 |

### Phase 2 — 体验增强（优先级：中）

| 步骤 | 任务 |
|------|------|
| 2.1 | 启动脚本 `Cursor/启动程序.bat` 指向 `PureEventTrack_GUI.exe` |
| 2.2 | Post analysis 结果 GUI 内嵌文本面板 |
| 2.3 | 用 `参考文档/*.raw` 做无相机 UI 调试（可选） |

### Phase 3 — Offline 与 polish（优先级：低）

| 步骤 | 任务 |
|------|------|
| 3.1 | Offline `.raw` 回放 + 「打开 RAW」+ PlaybackBar |
| 3.2 | 快捷键扩展 |
| 3.3 | 深色/浅色主题切换 |
| 3.4 | 与 CMaxTracker 统一安装包/目录结构 |

> 中文界面已在 Phase 1 完成（见 §3.4），不再列入 Phase 3。

---

## 十、风险与注意事项

| 风险 | 缓解措施 |
|------|----------|
| ImGui 与 OpenCV highgui 冲突 | GUI 版完全移除 `cv::namedWindow`，仅 CLI 保留 |
| 参数热更新导致跟踪状态不一致 | 修改 Tracker 参数时提示「将重置特征点」并调用 `tracker_.reset()` |
| ROI 变更后坐标系变化 | 重启相机时 `MotionAnalyzer` 整体重建 |
| 5 画面实时绑图 CPU 占用 | 右侧三图表限制 30Hz 刷新；L2/R1/R2/R3 增量绘制 |
| CMake 链接 OpenGL | Windows 添加 `opengl32`；ImGui backend 用 OpenGL2 |
| 中文界面乱码 | `/utf-8` 编译 + ImGui 加载微软雅黑 + Win32 宽字符标题 |
| 与 CMaxTracker 代码重复 | 中期可考虑抽取 `common/gui/` 共享库，Phase 1 先复制 |

---

## 十一、验收标准

### 功能验收

- [ ] 三列布局：P 参数栏 + L1/L2 图像 + R1~R3 图表，最大化无重叠
- [ ] 参数栏含 4 组 30 项，无预设/Apply 底栏按钮
- [ ] 界面中文，ImGui 无乱码
- [ ] `scale_um_per_px` 默认 0.86；ROI 默认居中半幅
- [ ] Live：开始 → 跟踪 → 停止 → 自动 CSV/PNG/post_analysis
- [ ] CLI 版 `pure_event_track.exe` 仍可独立编译

### 体验验收

- [ ] 布局：MenuBar / Toolbar / **P|L|R 三列** / PlaybackBar / StatusBar
- [ ] 隐藏参数栏后图像与图表区自动填满宽度
- [ ] 状态栏实时显示 events/rate/features/tracking 状态
- [ ] ZUPT / Overspeed 警告在 L1 叠加或 StatusBar 可见
- [ ] UI 帧率 ≥ 30 FPS（1080p 显示器）

---

## 十二、附录

### A. 参考源码索引

| 功能 | CMaxTracker 参考文件 | Cursor 对应文件 |
|------|---------------------|-----------------|
| GUI 主框架 | `src/main_gui.cpp` | 新建 `main_gui.cpp` |
| 三列主布局 | `renderMainDisplay()` | 新建 `renderMainDisplay()` + `renderParamsSidebar()` |
| 参数栏 | `renderParamsWindow()`（浮窗，作控件参考） | 新建固定左侧栏，非浮窗 |
| 轨迹/速度绘图 | `visualizer.cpp` (CMax) | `visualizer.cpp` (Cursor) |
| 运动分析 | `cmax_engine*.cpp` | `motion_analyzer.cpp` |
| 相机/SDK | DvsFileReader | `sdk_wrapper.cpp` |

### B. 命名建议

| 项目 | 建议 |
|------|------|
| 可执行文件 | `PureEventTrack_GUI.exe` |
| 窗口标题 | `纯事件跟踪 - KLT 运动分析` |
| CMake target | `pure_event_track_gui` |

---

## 十三、设计定稿清单

| 项 | 定稿内容 |
|----|----------|
| 范围 | Phase 1：Live 实时相机 only |
| 布局 | P(320px) \| L1+L2 图像 \| R1+R2+R3 图表 |
| 可调参数 | 4 组 30 项（§4.3） |
| 不可调 | 显示布局、后处理、预设 UI |
| 标定 | scale = 0.86 μm/px |
| ROI | 居中半幅 320,180,640,360 |
| 语言 | 中文 ImGui + 图表轴英文单位 |
| 路径 | `F:\Curser-weijv-1\opencv` + `DvsenseDriver` |

**设计阶段结束。** 遗留项均为实现细节（见下），不阻塞开工。

| 遗留（实现期处理） | 说明 |
|--------------------|------|
| OpenCV lib 子路径 | 在 `opencv/build/x64/vc17/lib` 实测确认 |
| `MotionAnalyzer` 加 setParams | 代码改造，设计已定义 |
| R2/R3 位移-时间图 | 从 visualizer 扩展，设计已定义 |

---

**文档状态**: v1.4 设计定稿  
**下一步**: Phase 1 编码实现
