# CMax Tracker - 基于 Contrast Maximization 的事件相机运动追踪

## 项目简介

本项目实现基于 **Contrast Maximization (对比度最大化)** 算法的事件相机运动追踪系统。

### 核心算法

Contrast Maximization 通过最大化扭曲事件图像 (IWE) 的对比度来估计运动速度：

1. 假设候选速度 v = (vx, vy)
2. 将事件"倒推"回参考时间点（运动补偿）
3. 生成 IWE 图像（扭曲事件图像）
4. 计算 IWE 的方差（对比度）
5. 寻找使方差最大的最优速度

### 项目结构

```
CMaxTracker/
├── include/           # 头文件
│   ├── dvs_event.h         # 事件数据结构
│   ├── cmax_engine.h       # Contrast Maximization 核心引擎
│   ├── raw_file_reader.h   # 原始数据文件读取器
│   └── visualizer.h        # 可视化模块
├── src/             # 源文件
│   ├── cmax_engine.cpp     # 核心算法实现
│   ├── raw_file_reader.cpp # 文件读取实现
│   ├── visualizer.cpp      # 可视化实现
│   └── main_offline.cpp    # 离线测试主程序
├── build/           # 构建目录
├── CMakeLists.txt   # CMake 配置
└── README.md        # 本文件
```

## 编译说明

### 环境要求

- Visual Studio 2022
- CMake 3.16+
- OpenCV 4.5+ (已配置路径: `F:/Curser-weijv-1/opencv`)
- C++17 支持

### 编译步骤

```powershell
# 1. 进入构建目录
cd F:\Curser-weijv-1\CMaxTracker\build

# 2. CMake 配置
cmake .. -G "Visual Studio 17 2022" -A x64

# 3. 编译
cmake --build . --config Release

# 或者使用 Visual Studio 打开 CMaxTracker.sln 编译
```

### 编译输出

编译成功后，可执行文件位于：
- `build/Release/cmax_offline.exe`

## 使用说明

### 基本用法

```powershell
# 使用默认参数处理录制文件
cmax_offline.exe "F:\Curser-weijv-1\参考文档\ffffffffffffffd0_20260528_152616.raw"

# 指定参数
cmax_offline.exe "data.raw" --width 1280 --height 720 --vy-max 1000 --batch-size 5000
```

### 命令行参数

| 参数 | 说明 | 默认值 |
|------|------|--------|
| `-w, --width` | 图像宽度 | 1280 |
| `-h, --height` | 图像高度 | 720 |
| `--vx-min` | X速度搜索下限 (px/s) | -50 |
| `--vx-max` | X速度搜索上限 (px/s) | 50 |
| `--vy-min` | Y速度搜索下限 (px/s) | 0 |
| `--vy-max` | Y速度搜索上限 (px/s) | 500 |
| `--batch-size` | 批次事件数量 | 5000 |
| `--batch-time` | 批次时间窗口 (us) | 10000 |
| `--scale` | 微米/像素比例 | 2.0 |
| `-o, --output` | 输出CSV文件路径 | 自动生成 |
| `--no-viz` | 关闭可视化窗口 | - |

### 三窗口可视化

程序运行时会显示三个窗口：

1. **Window 1: Raw Events** - 原始事件流可视化
   - 显示未经处理的原始 DVS 事件
   - 正事件 (ON): 橙蓝色
   - 负事件 (OFF): 蓝红色

2. **Window 2: CMax IWE** - 扭曲事件图像
   - 显示 Contrast Maximization 生成的 IWE 热力图
   - 边缘清晰度反映速度估计准确性
   - 叠加显示当前速度和方差值

3. **Window 3: Data Analysis** - 数据分析
   - 左侧：速度-时间曲线 (Speed vs Time)
   - 中间：位移-时间曲线 (X: 黄色, Y: 蓝色)
   - 右侧：运动轨迹 (2D Trajectory)

按 **ESC** 键可提前退出程序。

## 输出文件

### CSV 格式

输出文件包含以下字段：

| 字段 | 说明 | 单位 |
|------|------|------|
| `timestamp_us` | 时间戳 | 微秒 |
| `time_s` | 相对时间 | 秒 |
| `vx_pps` | X方向速度 | 像素/秒 |
| `vy_pps` | Y方向速度 | 像素/秒 |
| `speed_pps` | 合速度 | 像素/秒 |
| `variance` | IWE方差 | - |
| `displacement_x_um` | X累积位移 | 微米 |
| `displacement_y_um` | Y累积位移 | 微米 |
| `event_count` | 该批次事件数 | - |

## 参数调优指南

### 速度搜索范围

根据被测物体的实际运动速度调整：

```powershell
# 慢速运动 (微振动)
cmax_offline.exe data.raw --vx-min -10 --vx-max 10 --vy-min 0 --vy-max 100

# 快速运动
 cmax_offline.exe data.raw --vx-min -200 --vx-max 200 --vy-min 0 --vy-max 1000
```

### 批次大小

- **较大批次** (10000+): 计算稳定，但时间分辨率降低
- **较小批次** (2000-5000): 时间分辨率高，但可能受噪声影响

### 实时性能

程序会在控制台输出平均处理时间：
- 目标: 每批次处理时间 < 批次间隔
- 例如: 10ms 批次间隔，处理时间应 < 10ms

## 故障排除

### 问题：IWE 图像模糊，方差很低

**可能原因**: 速度搜索范围不包含真实速度

**解决方案**:
```powershell
# 扩大搜索范围
cmax_offline.exe data.raw --vx-min -100 --vx-max 100 --vy-min 0 --vy-max 1000
```

### 问题：处理速度太慢，无法实时

**可能原因**: 网格搜索步数太多

**解决方案**:
```powershell
# 减少网格步数（牺牲一点精度换取速度）
# 修改 cmax_engine.h 中的默认值:
# coarse_steps = 10 (原为 20)
# fine_steps = 5 (原为 10)
```

### 问题：位移漂移严重

**可能原因**: 方差阈值过低，无效估计被计入

**解决方案**:
```cpp
// 修改 cmax_engine.cpp 中的阈值
setVarianceThreshold(0.2f);  // 提高阈值
```

## 下一步开发

### Phase 2: 实时版本

集成 Dvsense SDK，实现实时采集和处理：

```cpp
// 取消 CMakeLists.txt 中实时程序的注释
// 实现 dvs_camera_driver.cpp
// 实现 main_online.cpp
```

### Phase 3: 性能优化

- OpenMP 并行优化（已实现基础框架）
- SIMD 指令加速
- GPU 加速 (CUDA/OpenCL)

### Phase 4: 高级功能

- 自适应速度范围
- 卡尔曼滤波平滑
- 多目标跟踪

## 参考资料

1. Gallego et al., "A Unifying Contrast Maximization Framework for Event Cameras", CVPR 2018
2. 项目文档: `参考文档/Contrast_Maximization_开发文档_3.0.md`

## 作者

CMax Tracker Development Team
