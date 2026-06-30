# 基于 Contrast Maximization 的事件相机微运动提取系统 - 开发文档 3.0

> **版本**: 3.0  
> **日期**: 2026-06-22  
> **核心算法**: Contrast Maximization (对比度最大化)  
> **适用场景**: 微距镜头下清晰花纹的平移运动检测

---

## 更新记录

### 2026-06-22 - GUI 版本设计
- 从命令行工具改为图形界面软件
- 统一单窗口布局，分区域显示
- 先处理数据，后交互浏览的 workflow  

---

## 一、资料清单与状态

### 1.1 已有资料 ✅

| 资料类型 | 文件名/路径 | 状态 | 用途 |
|---------|------------|------|------|
| 参考论文 | `参考文档\CVPR18_Gallego.pdf` | ✅ 已存在 | Contrast Maximization 原始论文 |
| 录制数据 | `参考文档\ffffffffffffffd0_20260528_152616.raw` | ✅ 已存在 | 离线调试测试数据 |
| DVS相机SDK | `F:\Curser- weijv-1\DvsenseDriver` | ✅ 已存在 | 事件数据采集 |
| OpenCV | `F:\Curser- weijv-1\opencv` | ✅ 已存在 | 图像处理与可视化 |
| 开发环境 | Visual Studio 2022 | ✅ 已安装 | 程序编译生成 |
| 参考文档1.0 | `参考开发文档 1.0.md` | ✅ 已存在 | 纯事件流 SAE 算法参考 |
| 参考文档2.0 | `开发参考文档 2.0.md` | ✅ 已存在 | CMax 算法设计参考 |
| SDK文档 | https://sdk.dvsense.com | ✅ 可访问 | Dvsense SDK 使用手册 |

### 1.2 需要补充的资料 ⚠️

| 资料类型 | 必要性 | 说明 | 建议获取方式 |
|---------|--------|------|-------------|
| **棋盘格标定板** | 🔴 必须 | 用于标定 `scale_um_per_px` (微米/像素) | 购买标准标定板或打印高精度棋盘格 |
| **标定板精确尺寸** | 🔴 必须 | 已知精确间距（如 0.5mm 或 1mm） | 购买时获取厂家标定证书 |
| **真实速度参考数据** | 🟡 可选 | 激光干涉仪或高精度编码器数据，用于验证算法精度 | 如有条件可获取对比验证 |

### 1.3 标定步骤说明

**为什么需要标定**：
CMax 算法输出速度单位是"像素/秒"，必须乘以尺度因子 `scale_um_per_px` 才能得到物理单位 μm/s。

**标定步骤**：
1. 将棋盘格标定板放置在与被测物体相同的工作距离
2. 使用 DVS 相机拍摄标定板（可移动标定板产生事件）
3. 在图像中测量棋盘格角点之间的像素距离
4. 计算：scale_um_per_px = 实际物理间距(μm) / 像素间距(px)
5. 示例：如果 1mm (1000μm) 的棋盘格在图像中为 500 像素，则 scale = 2.0 μm/px

---

## 二、Contrast Maximization 算法原理

### 2.1 核心思想

Contrast Maximization (CMax) 框架通过**最大化扭曲事件图像 (IWE) 的对比度**来估计运动参数。

**直观理解**：
- 当使用正确的运动参数将事件"倒推"回同一时间点时，事件会完美重合在真实的物理边缘上
- 此时生成的 IWE 图像具有最高的对比度（边缘最清晰）
- 因此，寻找使 IWE 对比度最大的运动参数，就是正确的运动估计

### 2.2 数学原理

#### 1) 运动补偿 (Event Warping)

对于时间窗口 ΔT 内的事件 $e_i = (x_i, y_i, t_i, p_i)$，假设平移速度为 $\mathbf{v} = (v_x, v_y)$，以窗口起始时间 $t_{ref}$ 为基准，投影坐标为：

```
x'_i = x_i - v_x · (t_i - t_ref)
y'_i = y_i - v_y · (t_i - t_ref)
```

#### 2) 扭曲事件图像 (IWE) 生成

将投影后的事件累加到二维图像矩阵 H，使用**双线性插值**处理亚像素坐标：

```
H(x, y) = Σ_i max(0, 1 - |x - x'_i|) · max(0, 1 - |y - y'_i|)
```

**注意**：极性 $p_i$ 统一取绝对值 1（只考虑边缘存在，不考虑亮暗变化方向）。

#### 3) 目标函数（方差最大化）

最大化 IWE 图像的空间方差：

```
σ²(v) = (1/N_px) · Σ_{x,y} (H(x,y) - μ)²
```

其中 μ 是图像 H 的像素平均值，$N_{px}$ 是有效像素总数。

### 2.3 算法流程图

```
┌─────────────────────────────────────────────────────────────┐
│                    Contrast Maximization 流程                │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│   输入：事件集合 E = {e_i}                                  │
│        e_i = (x_i, y_i, t_i, p_i)                         │
│                                                             │
│        ┌─────────────────────────────────────┐              │
│        │  对于候选速度 (vx, vy)              │              │
│        │                                   │              │
│        │  1. 运动补偿: x' = x - vx·Δt      │              │
│        │             y' = y - vy·Δt      │              │
│        │                                   │              │
│        │  2. 双线性插值累加 → IWE          │              │
│        │                                   │              │
│        │  3. 计算 IWE 方差 σ²              │              │
│        │                                   │              │
│        └────────────────┬──────────────────┘              │
│                         │                                 │
│                         ▼                                 │
│        ┌─────────────────────────────────────┐              │
│        │  优化器：寻找使 σ² 最大的 (vx, vy)  │              │
│        │                                   │              │
│        │  - 粗网格搜索：大范围低精度        │              │
│        │  - 细网格搜索：小范围高精度        │              │
│        └────────────────┬──────────────────┘              │
│                         │                                 │
│                         ▼                                 │
│   输出：最优速度 (vx*, vy*)                                 │
│        最大方差 σ²_max                                    │
│        扭曲事件图像 IWE                                   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

---

## 三、GUI 软件设计方案

### 3.1 整体架构（新版本）

```
┌─────────────────────────────────────────────────────────────────────────┐
│                    CMaxTracker GUI 单窗口应用程序                        │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  ┌─────────────────────────────────────────────────────────────────────┐ │
│  │                      顶部工具栏 (Toolbar)                           │ │
│  │  [打开文件] [开始处理] [停止] [参数设置] [导出结果] [关于]        │ │
│  └─────────────────────────────────────────────────────────────────────┘ │
│                                                                         │
│  ┌─────────────────────────────────────────────────────────────────────┐ │
│  │                    主显示区域 (Main Display)                         │ │
│  │                                                                     │ │
│  │   ┌───────────────┐  ┌───────────────┐  ┌───────────────────────┐   │ │
│  │   │               │  │               │  │                       │   │ │
│  │   │  原始事件流   │  │  IWE 热力图   │  │    数据分析图表       │   │ │
│  │   │   (左上)     │  │   (右上)      │  │    (下方大区域)      │   │ │
│  │   │   320×240    │  │   320×240     │  │     640×400          │   │ │
│  │   │               │  │               │  │                       │   │ │
│  │   └───────────────┘  └───────────────┘  │  ┌─────────┐┌──────┐│   │ │
│  │                                         │  │速度-时间││位移  ││   │ │
│  │   ┌───────────────────────────────────┐ │  │  曲线   ││轨迹  ││   │ │
│  │   │       播放控制条 + 时间轴         │ │  │         ││      ││   │ │
│  │   │  [◀◀] [◀] [▶] [▶▶] [滑块] [▶▶] │ │  └─────────┘└──────┘│   │ │
│  │   │       当前时间: 00:00:01.234      │ │                       │   │ │
│  │   └───────────────────────────────────┘ └───────────────────────┘   │ │
│  │                                                                     │ │
│  └─────────────────────────────────────────────────────────────────────┘ │
│                                                                         │
│  ┌─────────────────────────────────────────────────────────────────────┐ │
│  │                    底部状态栏 (Status Bar)                         │ │
│  │  文件: test.raw | 进度: 45% | 批次: 120/500 | 处理速度: 15.2 ms     │ │
│  └─────────────────────────────────────────────────────────────────────┘ │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.2 工作流程设计

```
┌─────────────────────────────────────────────────────────────────────────┐
│                         软件使用流程 (Workflow)                          │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  ┌─────────┐    ┌─────────────┐    ┌──────────────┐    ┌────────────┐  │
│  │ 1.启动  │ -> │ 2.选择文件  │ -> │ 3.处理数据   │ -> │ 4.浏览结果 │  │
│  │  软件   │    │  (点击打开) │    │  (后台计算)  │    │  (交互式)  │  │
│  └─────────┘    └─────────────┘    └──────────────┘    └────────────┘  │
│       │               │                  │                  │           │
│       ▼               ▼                  ▼                  ▼           │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │ 显示内容：                                                        │   │
│  │ • 文件选择对话框 (Windows Native)                                │   │
│  │ • 进度条 + 状态信息 ("正在处理批次 45/200...")                   │   │
│  │ • 处理完成后自动切换到浏览模式                                   │   │
│  │ • 播放控制条激活，可拖动查看任意时刻                              │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.3 界面组件详细设计

#### 3.3.1 顶部工具栏 (Toolbar)

| 按钮 | 功能 | 说明 |
|------|------|------|
| 📁 打开 | 选择 .raw 文件 | 弹出 Windows 文件选择对话框 |
| ▶ 处理 | 开始 CMax 计算 | 后台线程处理，显示进度 |
| ⏹ 停止 | 中断处理 | 可中途停止，保留已处理结果 |
| ⚙ 参数 | 打开设置面板 | 搜索范围、批次大小等参数 |
| 💾 导出 | 保存 CSV/视频 | 导出处理结果 |
| ❓ 关于 | 显示版本信息 | 软件信息和帮助 |

#### 3.3.2 主显示区域 - 四窗口布局

**窗口1: 原始事件流 (左上)**
- 尺寸: 320×240
- 显示: 去噪后的事件累积图像
- 颜色: ON事件=绿色, OFF事件=红色
- 功能: 显示原始输入，验证数据质量

**窗口2: IWE 热力图 (右上)**
- 尺寸: 320×240
- 显示: 对齐后的扭曲事件图像 (JET 颜色映射)
- 叠加: 当前估计速度 (vx, vy)
- 功能: 验证 CMax 优化质量

**窗口3: 数据分析 - 速度曲线 (左下)**
- 尺寸: 320×180
- 显示: 速度-时间曲线
  - X轴: 时间 (秒)
  - Y轴: 速度 (px/s 或 μm/s)
  - 曲线: vx (黄色), vy (蓝色), speed (绿色)
- 功能: 观察运动速度变化

**窗口4: 数据分析 - 位移/轨迹 (右下)**
- 尺寸: 320×180 (左侧位移曲线)
- 尺寸: 160×180 (右侧轨迹图)
- 显示: 
  - 位移-时间曲线 (X/Y 累积位移)
  - 运动轨迹 (XY平面投影)
- 功能: 观察累积位移和路径

#### 3.3.3 播放控制条 (Playback Control)

```
┌─────────────────────────────────────────────────────────────────────┐
│  [⏮]  [◀]  [▶/⏸]  [▶▶]  ├────────●────────┤  [时间显示]  │
└─────────────────────────────────────────────────────────────────────┘
```

| 控件 | 功能 | 快捷键 |
|------|------|--------|
| ⏮ 首帧 | 跳到开始 | Home |
| ◀ 前一帧 | 后退一个批次 | ← |
| ▶/⏸ 播放/暂停 | 自动播放/暂停 | Space |
| ▶▶ 后一帧 | 前进一个批次 | → |
| ● 进度滑块 | 拖动跳转任意位置 | - |
| 时间显示 | 显示当前时间戳 | - |

**播放速度设置**: 1x, 2x, 5x, 10x (倍速播放)

#### 3.3.4 底部状态栏 (Status Bar)

显示信息:
```
文件: fffffffffffffffd0_20260528_152616.raw | 状态: 处理完成 | 批次: 120/500 | 平均处理: 15.2 ms | 当前时间: 00:00:01.234
```

### 3.4 技术架构

#### 方案选型: Dear ImGui + OpenGL

| 方案 | 优点 | 缺点 | 结论 |
|------|------|------|------|
| Qt | 功能完整，成熟稳定 | 体积大，编译慢 | 备选 |
| **Dear ImGui** | 轻量，易集成，性能高 | 需自己管理布局 | ✅ **推荐** |
| MFC/Win32 | 原生 Windows | 老旧，开发繁琐 | 不推荐 |
| 纯 OpenCV | 简单 | 功能受限，不美观 | 过渡方案 |

**技术栈**:
- GUI: Dear ImGui ( docking 分支 )
- 渲染: OpenGL 3.3
- 图像: OpenCV (Mat → OpenGL texture)
- 字体: Noto Sans CJK (支持中文)

#### 软件架构图

```
┌─────────────────────────────────────────────────────────────────────────┐
│                           CMaxTrackerGUI                                │
│                              (主窗口)                                  │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  ┌─────────────────────┐  ┌─────────────────────────────────────────┐ │
│  │    GUI 层 (ImGui)    │  │         核心逻辑层 (Core)               │ │
│  │  ┌───────────────┐   │  │  ┌─────────────┐  ┌─────────────────┐   │ │
│  │  │ MainWindow    │   │  │  │ FileLoader  │  │ CMaxProcessor   │   │ │
│  │  │ - Toolbar     │   │  │  │ (SDK封装)   │  │ - 批次管理      │   │ │
│  │  │ - ImageViews  │   │  │  │ - 文件读取  │  │ - 进度回调      │   │ │
│  │  │ - PlaybackBar │◄─►│  │  │ - 格式解析  │  │ - 结果缓存      │   │ │
│  │  │ - StatusBar   │   │  │  └──────┬──────┘  └────────┬────────┘   │ │
│  │  └───────────────┘   │  │         │                  │              │ │
│  │         │            │  │         └──────────────────┘              │ │
│  │         ▼            │  │                    │                      │ │
│  │  ┌───────────────┐   │  │  ┌─────────────────▼─────────────────┐    │ │
│  │  │ OpenGLRenderer│   │  │  │         ResultsBuffer             │    │ │
│  │  │ - 纹理管理    │   │  │  │  - 批次结果数组                   │    │ │
│  │  │ - 图像渲染    │   │  │  │  - 查询接口                       │    │ │
│  │  └───────────────┘   │  │  │  - 导出功能                       │    │ │
│  └─────────────────────┘  │  │  └───────────────────────────────────┘    │ │
│                           │  └───────────────────────────────────────────┘ │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.5 核心类设计

#### 3.5.1 CMaxApplication (主应用类)

```cpp
class CMaxApplication {
public:
    // 生命周期
    bool Initialize(int width, int height);
    void Run();           // 主循环
    void Shutdown();
    
    // 文件操作
    void OpenFileDialog();                    // 弹出文件选择
    bool LoadFile(const std::string& path);   // 加载 raw 文件
    void StartProcessing();                    // 开始处理
    void StopProcessing();                     // 停止处理
    
    // 播放控制
    void Play();      // 开始播放
    void Pause();     // 暂停
    void Stop();      // 停止
    void SeekToBatch(int batchIndex);  // 跳转到指定批次
    void SetPlaybackSpeed(float speed); // 1x, 2x, 5x...
    
    // 渲染
    void Render();    // 一帧渲染
    
private:
    // GUI 组件
    ToolbarWidget toolbar_;
    ImageViewWidget rawEventView_;      // 原始事件窗口
    ImageViewWidget iweView_;           // IWE 窗口
    DataPlotWidget speedPlot_;          // 速度曲线
    DataPlotWidget displacementPlot_;   // 位移曲线
    TrajectoryViewWidget trajectoryView_; // 轨迹图
    PlaybackBarWidget playbackBar_;     // 播放控制
    StatusBarWidget statusBar_;         // 状态栏
    
    // 核心逻辑
    std::unique_ptr<FileLoader> fileLoader_;
    std::unique_ptr<CMaxProcessor> processor_;
    std::unique_ptr<ResultsBuffer> resultsBuffer_;
    
    // 状态
    enum class AppState { IDLE, LOADING, PROCESSING, READY, PLAYING };
    AppState state_ = AppState::IDLE;
    int currentBatch_ = 0;
    float playbackSpeed_ = 1.0f;
};
```

#### 3.5.2 ResultsBuffer (结果缓存)

```cpp
struct BatchResult {
    uint64_t timestamp;           // 时间戳
    std::vector<dvs::Event> events; // 原始事件
    cv::Mat iweImage;             // IWE 图像
    dvs::MotionEstimate motion;   // 运动估计
    dvs::MotionSample sample;     // 完整样本数据
};

class ResultsBuffer {
public:
    // 处理线程写入
    void AddResult(const BatchResult& result);
    void SetComplete(bool success);
    
    // GUI 线程读取
    size_t GetTotalBatches() const;
    const BatchResult& GetResult(size_t index) const;
    
    // 导出
    bool ExportToCSV(const std::string& path) const;
    bool ExportToVideo(const std::string& path) const;
    
private:
    std::vector<BatchResult> results_;
    std::mutex mutex_;
};
```

### 3.6 关键交互逻辑

#### 场景1: 打开文件 → 处理 → 浏览

```
用户点击"打开" → 弹出文件对话框 → 选择 .raw 文件
    ↓
加载文件信息 (分辨率、时长、事件数) → 显示在状态栏
    ↓
自动/手动点击"处理" → 启动后台处理线程
    ↓
实时更新: 进度条 + 当前批次显示 + 预计剩余时间
    ↓
处理完成 → 自动切换到浏览模式
    ↓
激活播放控制条 → 显示第一帧 → 可播放/拖动
```

#### 场景2: 拖动时间轴

```
用户拖动进度滑块 → 计算目标批次索引
    ↓
从 ResultsBuffer 查询该批次数据
    ↓
更新所有显示窗口:
    - rawEventView_.SetImage(result.events)
    - iweView_.SetImage(result.iweImage)
    - speedPlot_.SetCurrentTime(result.timestamp)
    - 更新曲线高亮当前点
    ↓
重绘界面
```

#### 场景3: 播放模式

```
用户点击"播放" → 启动定时器/循环
    ↓
每 33ms (30fps) 或按倍速:
    currentBatch_ += playbackSpeed_
    if (currentBatch_ >= total) 循环或停止
    ↓
调用 SeekToBatch(currentBatch_) 更新显示
    ↓
检查用户是否点击"暂停" → 停止定时器
```

### 3.8 旧架构核心模块说明 (保留参考)

#### 模块一：DvsCameraDriver (SDK 封装层)

**功能**：接入 Dvsense SDK 的异步事件回调，提供统一的事件数据接口。

**关键特性**：
- 与 SDK `Event2D` 内存布局二进制兼容，可直接 `reinterpret_cast`
- 支持 ROI 配置、Bias 调整、事件过滤
- 支持原始数据录制

**接口**：
```cpp
bool open(const std::string& serial = "");
bool configureBias(int diff_on, int diff_off, int hpf, int refr);
bool configureROI(int x, int y, int w, int h);
bool startStreaming(EventCallback cb);
```

#### 模块二：Event Buffer (双缓冲队列)

**功能**：累积事件数据，触发 CMax 引擎处理。

**触发策略**（二选一）：
- **事件数量触发**：N = 5000 个事件
- **时间窗口触发**：ΔT = 10 ms

**设计考虑**：
- 微振动场景事件稀疏，建议采用时间窗口触发
- 缓冲区满时送入 CMax 引擎，同时切换到备用缓冲区接收新数据

#### 模块三：CMaxFlowEngine (核心算法)

**功能**：实现 Contrast Maximization 算法，估计运动速度。

**核心方法**：
```cpp
struct MotionEstimate {
    float vx_pps;        // X方向速度 (像素/秒)
    float vy_pps;        // Y方向速度 (像素/秒)
    float variance;      // 最大方差值 (对比度)
    uint64_t timestamp;  // 时间戳
    bool valid;          // 是否有效
};

MotionEstimate estimate(const std::vector<dvs::Event>& events);
void getIWEImage(cv::Mat& out) const;  // 获取最后一次 IWE 图像
```

**优化策略**：
- 粗细网格搜索：粗搜索大范围低精度，细搜索小范围高精度
- 搜索空间限制（已知向下平移）：
  - $v_x$: [-10, 10] px/s（水平几乎无运动）
  - $v_y$: [0, 1000] px/s（正向下方向）

#### 模块四：MotionAnalyzer (结果融合)

**功能**：累积 CMax 输出，计算位移，生成数据文件。

**位移积分**：
```
dx_um += vx_pps × scale_um_per_px × Δt
dy_um += vy_pps × scale_um_per_px × Δt
```

**输出格式**：
- CSV 文件：包含时间戳、速度、位移、方差等
- 二进制文件：用于高效后处理

#### 模块五：Visualization (三窗口可视化)

**窗口1：Raw Events (原始事件流)**
- 尺寸：640×400
- 显示：未经处理的原始 DVS 事件
- 特点：时间衰减（旧事件淡出）、颜色编码（正负事件不同色）

**窗口2：CMax IWE (扭曲事件图像)**
- 尺寸：640×400
- 显示：对比度最大化后的 IWE 热力图
- 用途：验证优化质量（边缘清晰度反映估计准确性）

**窗口3：Data Analysis (数据分析图表)**
- 尺寸：900×400
- 显示：
  - 左半区：速度-时间曲线 (v-t Curve)
  - 右半区：位移-时间曲线 (d-t Curve)

---

## 四、核心算法实现详解

### 4.1 IWE (Image of Warped Events) 生成

```cpp
void CMaxFlowEngine::generateIWE(
    const std::vector<dvs::Event>& events,
    float vx, float vy,
    cv::Mat& iwe, float& variance) 
{
    // 1. 初始化 IWE 图像（单通道浮点）
    iwe = cv::Mat::zeros(H_, W_, CV_32F);
    
    if (events.empty()) {
        variance = 0.0f;
        return;
    }
    
    // 2. 以第一个事件的时间为参考
    uint64_t t_ref = events.front().timestamp;
    
    // 3. 遍历所有事件，进行运动补偿和双线性插值
    for (const auto& e : events) {
        // 时间差 (转换为秒)
        float dt = (e.timestamp - t_ref) * 1e-6f;
        
        // 运动补偿：倒推坐标
        float x_proj = e.x - vx * dt;
        float y_proj = e.y - vy * dt;
        
        // 双线性插值到整数像素网格
        int x0 = static_cast<int>(std::floor(x_proj));
        int y0 = static_cast<int>(std::floor(y_proj));
        float fx = x_proj - x0;
        float fy = y_proj - y0;
        
        // 四个邻居的权重
        float w00 = (1 - fx) * (1 - fy);
        float w01 = (1 - fx) * fy;
        float w10 = fx * (1 - fy);
        float w11 = fx * fy;
        
        // 累加（忽略极性，统一按 +1 累加）
        if (x0 >= 0 && x0 < W_-1 && y0 >= 0 && y0 < H_-1) {
            iwe.at<float>(y0, x0) += w00;
            iwe.at<float>(y0+1, x0) += w01;
            iwe.at<float>(y0, x0+1) += w10;
            iwe.at<float>(y0+1, x0+1) += w11;
        }
    }
    
    // 4. 计算方差（对比度）
    cv::Scalar mean, stddev;
    cv::meanStdDev(iwe, mean, stddev);
    variance = stddev[0] * stddev[0];  // 方差 = 标准差²
}
```

### 4.2 网格搜索优化器

```cpp
CMaxFlowEngine::MotionEstimate CMaxFlowEngine::optimize(
    const std::vector<dvs::Event>& events) 
{
    MotionEstimate result;
    result.valid = false;
    result.variance = 0.0f;
    
    float best_vx = 0.0f, best_vy = 0.0f;
    float best_variance = 0.0f;
    
    cv::Mat iwe;
    float variance;
    
    // ========== 第一阶段：粗网格搜索 ==========
    float vx_step = (vx_max_ - vx_min_) / grid_steps_;
    float vy_step = (vy_max_ - vy_min_) / grid_steps_;
    
    for (int i = 0; i <= grid_steps_; ++i) {
        float vx = vx_min_ + i * vx_step;
        for (int j = 0; j <= grid_steps_; ++j) {
            float vy = vy_min_ + j * vy_step;
            
            generateIWE(events, vx, vy, iwe, variance);
            
            if (variance > best_variance) {
                best_variance = variance;
                best_vx = vx;
                best_vy = vy;
            }
        }
    }
    
    // ========== 第二阶段：细网格搜索 ==========
    float fine_range = vx_step;  // 在粗搜索最优值附近细化
    float fine_step = fine_range / 10;
    
    for (float vx = best_vx - fine_range; vx <= best_vx + fine_range; vx += fine_step) {
        for (float vy = best_vy - fine_range; vy <= best_vy + fine_range; vy += fine_step) {
            generateIWE(events, vx, vy, iwe, variance);
            
            if (variance > best_variance) {
                best_variance = variance;
                best_vx = vx;
                best_vy = vy;
            }
        }
    }
    
    // 填充结果
    result.vx_pps = best_vx;
    result.vy_pps = best_vy;
    result.variance = best_variance;
    result.valid = (best_variance > variance_threshold_);
    result.timestamp = events.empty() ? 0 : events.back().timestamp;
    
    // 保存最后一次 IWE 用于可视化
    last_iwe_ = iwe.clone();
    
    return result;
}
```

### 4.3 双线性插值说明

双线性插值是 IWE 生成的关键，它将亚像素坐标的事件能量分配到周围的四个整数像素：

```
        (x0, y0)    (x0+1, y0)
           ┌──────────┐
           │ w00 │ w10│
    (x',y')●──────────┘
           │ w01 │ w11│
           └──────────┘
        (x0, y0+1) (x0+1, y0+1)

w00 = (1-fx) * (1-fy)  // 左上
w10 = fx * (1-fy)      // 右上
w01 = (1-fx) * fy      // 左下
w11 = fx * fy          // 右下
```

**为什么需要双线性插值**：
- 事件坐标是整数像素位置
- 但运动补偿后的投影坐标通常是亚像素位置
- 直接四舍五入会导致像素化失真
- 双线性插值能保持边缘平滑，提高优化精度

---

## 五、开发计划与任务清单

### Phase 1：项目搭建与基础架构

- [ ] 创建 Visual Studio 2022 项目
- [ ] 配置 OpenCV 和 Dvsense SDK 路径
- [ ] 实现 `dvs::Event` 基础数据结构
- [ ] 实现 `DvsCameraDriver` SDK 封装层
- [ ] 测试相机连接和事件回调

### Phase 2：核心算法实现

- [ ] 实现 `CMaxFlowEngine` 类框架
- [ ] 实现 `generateIWE()` 双线性插值
- [ ] 实现网格搜索优化器（粗搜索 + 细搜索）
- [ ] 实现事件缓冲队列 (Batch Buffer)
- [ ] 单元测试：用模拟数据验证算法正确性

### Phase 3：运动分析与数据处理

- [ ] 实现 `MotionAnalyzer` 类
- [ ] 实现位移积分计算
- [ ] 实现 CSV 文件输出
- [ ] 实现二进制文件输出
- [ ] 集成 CMax 引擎到分析流程

### Phase 4：GUI 界面实现

- [ ] 集成 Dear ImGui + OpenGL 框架
- [ ] 实现主窗口框架 (菜单栏、状态栏)
- [ ] 实现文件选择对话框封装
- [ ] 实现四窗口布局 (Raw/IWE/Speed/Displacement)
- [ ] 实现播放控制条 (进度滑块、播放按钮)
- [ ] 实现参数设置面板
- [ ] 中文字体支持与界面美化

### Phase 5：数据处理与浏览

- [ ] 实现 ResultsBuffer (结果缓存)
- [ ] 实现后台处理线程
- [ ] 实现进度条更新机制
- [ ] 实现播放控制 (播放/暂停/拖动)
- [ ] 实现结果导出 (CSV/视频)

### Phase 6：调试优化与验证

- [ ] 使用录制数据离线测试
- [ ] 参数调优（搜索范围、网格步数、方差阈值）
- [ ] 性能优化（OpenMP 并行、SIMD 加速）
- [ ] GUI 响应优化（异步处理、双缓冲）
- [ ] 编写使用文档

---

## 六、关键参数与调优指南

### 6.1 推荐参数初始值

| 参数 | 初始值 | 说明 | 调优建议 |
|------|--------|------|---------|
| `scale_um_per_px` | **必须标定** | 微米/像素 | 用棋盘格标定板测量 |
| `batch_event_count` | 5000 | 批处理事件数 | 事件稀疏时减小 |
| `batch_time_ms` | 10 ms | 批处理时间窗口 | 需要高频输出时减小 |
| `grid_steps_coarse` | 20 | 粗网格搜索步数 | 搜索范围大时增大 |
| `grid_steps_fine` | 10 | 细网格搜索步数 | 精度要求高时增大 |
| `vx_min/vx_max` | -10 ~ 10 px/s | 水平速度搜索范围 | 根据实际运动调整 |
| `vy_min/vy_max` | 0 ~ 1000 px/s | 垂直速度搜索范围 | 根据实际运动调整 |
| `variance_threshold` | 0.1 | 方差有效性阈值 | 低于此值认为估计无效 |
| `roi_x/y/w/h` | 根据标记位置 | ROI 区域 | 只保留标签区域，减少计算 |

### 6.2 常见问题与解决方案

| 现象 | 可能原因 | 解决方案 |
|------|---------|----------|
| IWE 边缘模糊/拖尾 | 速度搜索范围不包含真实速度 | 扩大搜索范围，特别是 $v_y$ |
| 输出速度跳变不稳定 | 事件稀疏或噪声干扰 | 加入时间连续性约束或卡尔曼滤波 |
| 处理速度跟不上相机 | 批处理窗口太小或网格搜索太密 | 增大 N 或减小网格步数 |
| 高频振动丢失 | 批处理时间窗口过大 | 减小 ΔT，使用自适应窗口 |
| IWE 显示为分散点云 | 速度估计严重错误 | 检查参数设置和事件质量 |
| 所有事件压缩成一条线 | 事件坍缩（优化器异常） | 加入速度正则化项，检查 IWE |

### 6.3 IWE 图像解读标准

| IWE 显示特征 | 含义 | 判断 |
|-------------|------|------|
| **清晰锐利的边缘** | 速度估计正确，事件完美重合 | ✅ 优化成功 |
| **边缘模糊/拖尾** | 速度估计有偏差 | ⚠️ 需调整搜索范围 |
| **分散的点云** | 速度估计严重错误 | ❌ 检查参数设置 |
| **多条平行线** | 周期性纹理，可能存在多解 | ⚠️ 需限制速度范围 |

---

## 七、风险提示

| 风险 | 描述 | 缓解措施 |
|------|------|----------|
| **事件坍缩** | 优化器将所有事件压缩到一条线，方差虚高 | 加入速度正则化项；检查 IWE 可视化 |
| **局部最优** | 网格搜索陷入局部最优解 | 使用粗细结合的搜索策略；扩大初始搜索范围 |
| **高频振动丢失** | 批处理窗口过大导致高频信号被平均 | 减小 ΔT；使用自适应窗口 |
| **纹理不足** | 被测物体表面缺乏清晰花纹 | 添加人工标记；使用主动照明 |
| **标定误差** | scale_um_per_px 不准确导致位移误差 | 仔细标定，使用高精度标定板 |

---

## 八、附录

### 8.1 快速公式参考

```cpp
// 运动补偿 (Warping)
x' = x - vx * dt
y' = y - vy * dt

// 双线性插值权重
w00 = (1 - fx) * (1 - fy)
w01 = (1 - fx) * fy
w10 = fx * (1 - fy)
w11 = fx * fy

// 目标函数 (方差)
σ² = (1/N) * Σ(H(x,y) - μ)²

// 位移积分
dx_um += vx_pps * scale_um_per_px * Δt
dy_um += vy_pps * scale_um_per_px * Δt
```

### 8.2 输出数据结构

CSV 文件格式：
```csv
timestamp_us,time_s,vx_pps,vy_pps,speed_pps,variance,displacement_x,displacement_y
```

数据字段说明：

| 字段 | 单位 | 说明 |
|------|------|------|
| `timestamp_us` | μs | 事件时间戳（原始相机时间） |
| `time_s` | s | 相对时间（从采集开始） |
| `vx_pps` | px/s | X 方向速度（像素/秒） |
| `vy_pps` | px/s | Y 方向速度（像素/秒） |
| `speed_pps` | px/s | 合速度 √(vx² + vy²) |
| `variance` | - | IWE 图像方差（CMax 优化目标值） |
| `displacement_x` | μm | X 方向累积位移 |
| `displacement_y` | μm | Y 方向累积位移 |

### 8.3 参考文献

1. **Gallego et al., 2018** - "A Unifying Contrast Maximization Framework for Event Cameras" (CVPR 2018)
   - Contrast Maximization 原始论文
   - 论文地址：http://rpg.ifi.uzh.ch/docs/CVPR18_Gallego.pdf

2. **Shiba et al., 2022** - "Secrets of Event-Based Optical Flow" (ECCV 2022)
   - 光流估计优化技术
   - 代码：https://github.com/tub-rip/event_based_optical_flow

3. **Event-based Vision Survey** - Gallego et al., 2020
   - 事件相机综述，第 4.1 节详细介绍 CMax

4. **Dvsense SDK 文档** - https://sdk.dvsense.com
   - 相机配置和事件数据接口

---

> **文档结束**  
> 本文档用于指导基于 Contrast Maximization 算法的事件相机微运动提取系统开发。  
> 如有疑问或需要补充，请联系项目负责人。
