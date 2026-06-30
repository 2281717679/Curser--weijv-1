#pragma once

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <vector>

namespace cmax {

/**
 * Contrast Maximization 核心引擎
 * 
 * 算法流程:
 * 1. 接收一批事件
 * 2. 对每组候选速度 (vx, vy)，生成扭曲事件图像 (IWE)
 * 3. 计算 IWE 的方差（对比度）
 * 4. 寻找使方差最大的速度
 */
class CMaxEngine {
public:
    /**
     * 构造函数
     * 
     * @param img_width 图像宽度
     * @param img_height 图像高度
     * @param vx_min X方向速度搜索下限 (px/s)
     * @param vx_max X方向速度搜索上限 (px/s)
     * @param vy_min Y方向速度搜索下限 (px/s)
     * @param vy_max Y方向速度搜索上限 (px/s)
     * @param coarse_steps 粗网格搜索步数 (默认20)
     * @param fine_steps 细网格搜索步数 (默认10)
     */
    CMaxEngine(int img_width, int img_height,
               float vx_min = -50.0f, float vx_max = 50.0f,
               float vy_min = 0.0f, float vy_max = 500.0f,
               int coarse_steps = 20, int fine_steps = 10);
    
    /**
     * 处理一批事件，估计运动速度
     * 
     * @param events 事件数组
     * @return 运动估计结果
     */
    dvs::MotionEstimate estimate(const std::vector<dvs::Event>& events);
    
    /**
     * 获取最后一次生成的 IWE 图像（用于可视化）
     * 
     * @param out 输出图像 (CV_32F 单通道)
     */
    void getLastIWE(cv::Mat& out) const;
    
    /**
     * 获取最后一次 IWE 的热力图可视化（归一化到 0-255）
     * 
     * @param out 输出图像 (CV_8UC3 彩色)
     * @param colormap OpenCV 颜色映射类型 (默认 COLORMAP_JET)
     */
    void getLastIWEColor(cv::Mat& out, int colormap = cv::COLORMAP_JET) const;
    
    /**
     * 设置搜索范围（运行时调整）
     */
    void setSearchRange(float vx_min, float vx_max, 
                        float vy_min, float vy_max);
    
    /**
     * 设置网格搜索步数
     */
    void setGridSteps(int coarse_steps, int fine_steps);
    
    /**
     * 设置方差阈值（低于此值认为估计无效）
     */
    void setVarianceThreshold(float threshold);
    
    /**
     * 重置内部状态
     */
    void reset();
    
    /**
     * 启用/禁用高精度三层网格模式（模式2）
     */
    void setHighPrecisionMode(bool enable);
    
    /**
     * 设置三层网格参数（仅模式2使用）
     */
    void setMultiLevelParams(float coarse_range, int coarse_steps,
                             float medium_range, int medium_steps,
                             float fine_range, int fine_steps,
                             bool enable_subpixel);
    
    /**
     * 高精度三层网格搜索（模式2核心）
     */
    void multiLevelSearch(const std::vector<dvs::Event>& events,
                          float& best_vx, float& best_vy, float& best_var);

private:
    // 图像尺寸
    int W_, H_;
    
    // 速度搜索范围
    float vx_min_, vx_max_, vy_min_, vy_max_;
    
    // 网格搜索步数
    int coarse_steps_;
    int fine_steps_;
    
    // 方差阈值
    float variance_threshold_;
    
    // 缓存最后一次 IWE 图像
    cv::Mat last_iwe_;
    
    // 最优速度（用于连续性约束）
    float last_vx_, last_vy_;
    bool has_last_estimate_;
    
    // 高精度模式2配置
    bool high_precision_mode_ = false;
    float ml_coarse_range_ = 300.0f;
    int ml_coarse_steps_ = 20;
    float ml_medium_range_ = 50.0f;
    int ml_medium_steps_ = 25;
    float ml_fine_range_ = 5.0f;
    int ml_fine_steps_ = 20;
    bool ml_enable_subpixel_ = true;
    
    /**
     * 生成扭曲事件图像 (IWE)
     * 
     * @param events 输入事件
     * @param vx X方向速度 (px/s)
     * @param vy Y方向速度 (px/s)
     * @param iwe 输出 IWE 图像 (CV_32F)
     * @return 图像方差
     */
    float generateIWE(const std::vector<dvs::Event>& events,
                      float vx, float vy,
                      cv::Mat& iwe) const;
    
    /**
     * 双线性插值累加事件到 IWE
     */
    void bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const;
    
    /**
     * 粗网格搜索
     */
    void coarseSearch(const std::vector<dvs::Event>& events,
                      float& best_vx, float& best_vy, float& best_var);
    
    /**
     * 细网格搜索（在最优值附近细化）
     */
    void fineSearch(const std::vector<dvs::Event>& events,
                    float center_vx, float center_vy, float range,
                    float& best_vx, float& best_vy, float& best_var);
};

} // namespace cmax
