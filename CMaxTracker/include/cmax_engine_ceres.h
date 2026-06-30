#pragma once

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <vector>
#include <functional>

namespace cmax {

/**
 * Ceres-based Contrast Maximization 优化引擎
 * 
 * 使用梯度优化快速收敛到最优速度，替代暴力网格搜索
 */
class CMaxEngineCeres {
public:
    CMaxEngineCeres(int img_width, int img_height,
                    float vx_min = -100.0f, float vx_max = 100.0f,
                    float vy_min = -100.0f, float vy_max = 100.0f);
    
    ~CMaxEngineCeres();
    
    /**
     * 处理一批事件，使用梯度优化估计运动
     */
    dvs::MotionEstimate estimate(const std::vector<dvs::Event>& events);
    
    /**
     * 获取最后一次生成的 IWE 图像
     */
    void getLastIWE(cv::Mat& out) const;
    void getLastIWEColor(cv::Mat& out, int colormap = cv::COLORMAP_JET) const;
    
    void setSearchRange(float vx_min, float vx_max,
                        float vy_min, float vy_max);
    void setVarianceThreshold(float threshold);
    void reset();

    /**
     * 设置优化参数
     */
    void setOptimizationParams(int max_iterations = 50, double tolerance = 1e-6);

    /**
     * 设置快速模式参数
     */
    void setFastMode(bool enabled, int downsample_factor = 2);
    void setMaxEvents(int max_events);

private:
    // 图像尺寸
    int W_, H_;

    // 速度搜索范围
    float vx_min_, vx_max_, vy_min_, vy_max_;
    float variance_threshold_;

    // 优化参数
    int max_iterations_;
    double tolerance_;

    // 快速模式参数
    bool fast_mode_;
    int downsample_factor_;
    int max_events_;

    // 状态
    cv::Mat last_iwe_full_;  // 全尺寸 IWE
    cv::Mat last_iwe_ds_;    // 降采样 IWE
    float last_vx_, last_vy_;
    bool has_last_estimate_;
    
    // 当前事件缓存（用于回调函数）
    std::vector<dvs::Event> current_events_;
    uint64_t t_ref_;
    
    // 生成 IWE
    float generateIWE(const std::vector<dvs::Event>& events,
                        float vx, float vy, cv::Mat& iwe) const;
    void bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const;
    
    // 计算方差和梯度（使用有限差分）
    void computeVarianceAndGradient(const std::vector<dvs::Event>& events,
                                       float vx, float vy,
                                       float& variance, float& grad_vx, float& grad_vy);
    
    // 简单的梯度上升优化（无需 Ceres 库）
    bool gradientAscent(const std::vector<dvs::Event>& events,
                         float init_vx, float init_vy,
                         float& best_vx, float& best_vy, float& best_var);
    
    // 多起点优化（避免局部最优）
    bool multiStartOptimization(const std::vector<dvs::Event>& events,
                                 float& best_vx, float& best_vy, float& best_var);
};

} // namespace cmax
