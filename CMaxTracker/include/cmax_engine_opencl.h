#pragma once

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <vector>

// OpenCL support - requires OpenCL SDK to be installed
// For now, this is a stub that falls back to CPU implementation
#define OPENCL_AVAILABLE 0

#if OPENCL_AVAILABLE
#ifdef _WIN32
#include <CL/cl.h>
#else
#include <CL/cl.h>
#endif
#endif

namespace cmax {

/**
 * OpenCL 加速的 Contrast Maximization 引擎 (Stub - 需要 OpenCL SDK)
 * 
 * 当前实现回退到 CPU 模式
 * 如需 GPU 加速，请安装 Intel/NVIDIA/AMD OpenCL SDK
 */
class CMaxEngineOpenCL {
public:
    CMaxEngineOpenCL(int img_width, int img_height,
                     float vx_min = -100.0f, float vx_max = 100.0f,
                     float vy_min = -100.0f, float vy_max = 100.0f,
                     int coarse_steps = 5, int fine_steps = 3);
    
    ~CMaxEngineOpenCL();
    
    /**
     * 初始化 OpenCL 设备和内核
     * @return 是否成功初始化 GPU
     */
    bool initialize();
    
    /**
     * 检查是否可用 GPU 加速
     */
    bool isGPUAvailable() const { return initialized_; }
    
    /**
     * 处理一批事件
     */
    dvs::MotionEstimate estimate(const std::vector<dvs::Event>& events);
    
    /**
     * 获取最后一次生成的 IWE 图像
     */
    void getLastIWE(cv::Mat& out) const;
    void getLastIWEColor(cv::Mat& out, int colormap = cv::COLORMAP_JET) const;
    
    void setSearchRange(float vx_min, float vx_max, 
                        float vy_min, float vy_max);
    void setGridSteps(int coarse_steps, int fine_steps);
    void setVarianceThreshold(float threshold);
    void reset();

private:
    // 图像尺寸
    int W_, H_;
    
    // 速度搜索范围
    float vx_min_, vx_max_, vy_min_, vy_max_;
    int coarse_steps_, fine_steps_;
    float variance_threshold_;
    
    // 状态
    bool initialized_;
    cv::Mat last_iwe_;
    float last_vx_, last_vy_;
    bool has_last_estimate_;
    
    // CPU 回退实现
    dvs::MotionEstimate estimateCPU(const std::vector<dvs::Event>& events);
    float generateIWE(const std::vector<dvs::Event>& events,
                        float vx, float vy, cv::Mat& iwe) const;
    void bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const;
    void coarseSearchCPU(const std::vector<dvs::Event>& events,
                         float& best_vx, float& best_vy, float& best_var);
    void fineSearchCPU(const std::vector<dvs::Event>& events,
                       float center_vx, float center_vy, float range,
                       float& best_vx, float& best_vy, float& best_var);
};

} // namespace cmax
