#include "cmax_engine.h"
#include <cmath>
#include <algorithm>
#include <opencv2/imgproc.hpp>

namespace cmax {

CMaxEngine::CMaxEngine(int img_width, int img_height,
                       float vx_min, float vx_max,
                       float vy_min, float vy_max,
                       int coarse_steps, int fine_steps)
    : W_(img_width), H_(img_height),
      vx_min_(vx_min), vx_max_(vx_max),
      vy_min_(vy_min), vy_max_(vy_max),
      coarse_steps_(coarse_steps), fine_steps_(fine_steps),
      variance_threshold_(0.1f),
      last_vx_(0), last_vy_(0), has_last_estimate_(false)
{
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
}

dvs::MotionEstimate CMaxEngine::estimate(const std::vector<dvs::Event>& events) {
    dvs::MotionEstimate result;
    
    if (events.empty()) {
        result.valid = false;
        return result;
    }
    
    float best_vx = 0, best_vy = 0, best_var = 0;
    
    if (high_precision_mode_) {
        // ===== 模式2：高精度三层网格搜索 =====
        multiLevelSearch(events, best_vx, best_vy, best_var);
    } else {
        // ===== 模式1：默认两层搜索 =====
        // 阶段1：粗网格搜索
        float coarse_vx = 0, coarse_vy = 0, coarse_var = 0;
        coarseSearch(events, coarse_vx, coarse_vy, coarse_var);
        
        // 阶段2：细网格搜索
        float coarse_step_x = (vx_max_ - vx_min_) / coarse_steps_;
        float coarse_step_y = (vy_max_ - vy_min_) / coarse_steps_;
        float fine_range = std::max(coarse_step_x, coarse_step_y);
        
        best_vx = coarse_vx; best_vy = coarse_vy; best_var = coarse_var;
        fineSearch(events, coarse_vx, coarse_vy, fine_range, 
                   best_vx, best_vy, best_var);
    }
    
    // ===== 填充结果 =====
    result.vx_pps = best_vx;
    result.vy_pps = best_vy;
    result.variance = best_var;
    result.timestamp = events.back().timestamp;
    result.valid = (best_var > variance_threshold_);
    
    // 保存最后一次估计（用于连续性约束）
    if (result.valid) {
        last_vx_ = best_vx;
        last_vy_ = best_vy;
        has_last_estimate_ = true;
    }
    
    return result;
}

float CMaxEngine::generateIWE(const std::vector<dvs::Event>& events,
                              float vx, float vy,
                              cv::Mat& iwe) const {
    // 初始化 IWE 图像
    iwe = cv::Mat::zeros(H_, W_, CV_32F);
    
    if (events.empty()) {
        return 0.0f;
    }
    
    // 参考时间（第一个事件的时间）
    uint64_t t_ref = events.front().timestamp;
    
    // 遍历所有事件，进行运动补偿和双线性插值
    for (const auto& e : events) {
        // 时间差（转换为秒）
        float dt = static_cast<float>(e.timestamp - t_ref) * 1e-6f;
        
        // 运动补偿：倒推坐标
        float x_proj = static_cast<float>(e.x) - vx * dt;
        float y_proj = static_cast<float>(e.y) - vy * dt;
        
        // 双线性插值累加
        // 忽略极性，统一按 +1 累加（防止正负事件抵消）
        bilinearAccumulate(iwe, x_proj, y_proj, 1.0f);
    }
    
    // 计算方差（对比度）
    cv::Scalar mean, stddev;
    cv::meanStdDev(iwe, mean, stddev);
    float variance = static_cast<float>(stddev[0] * stddev[0]);
    
    return variance;
}

void CMaxEngine::bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const {
    // 整数部分
    int x0 = static_cast<int>(std::floor(x));
    int y0 = static_cast<int>(std::floor(y));
    
    // 小数部分
    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);
    
    // 边界检查（确保四个邻居都在图像内）
    if (x0 < 0 || x0 >= W_ - 1 || y0 < 0 || y0 >= H_ - 1) {
        return;
    }
    
    // 双线性权重
    float w00 = (1.0f - fx) * (1.0f - fy) * weight;
    float w01 = (1.0f - fx) * fy * weight;
    float w10 = fx * (1.0f - fy) * weight;
    float w11 = fx * fy * weight;
    
    // 累加到四个邻居
    iwe.at<float>(y0, x0) += w00;
    iwe.at<float>(y0 + 1, x0) += w01;
    iwe.at<float>(y0, x0 + 1) += w10;
    iwe.at<float>(y0 + 1, x0 + 1) += w11;
}

void CMaxEngine::coarseSearch(const std::vector<dvs::Event>& events,
                              float& best_vx, float& best_vy, float& best_var) {
    best_vx = 0;
    best_vy = 0;
    best_var = 0;
    
    cv::Mat iwe;
    
    float vx_step = (vx_max_ - vx_min_) / coarse_steps_;
    float vy_step = (vy_max_ - vy_min_) / coarse_steps_;
    
    #ifdef _OPENMP
    // OpenMP 并行化（如果可用）
    int total_iters = (coarse_steps_ + 1) * (coarse_steps_ + 1);
    #pragma omp parallel for schedule(dynamic)
    for (int idx = 0; idx < total_iters; ++idx) {
        int i = idx / (coarse_steps_ + 1);
        int j = idx % (coarse_steps_ + 1);
    #else
    for (int i = 0; i <= coarse_steps_; ++i) {
        for (int j = 0; j <= coarse_steps_; ++j) {
    #endif
            float vx = vx_min_ + i * vx_step;
            float vy = vy_min_ + j * vy_step;
            
            cv::Mat local_iwe;
            float var = generateIWE(events, vx, vy, local_iwe);
            
            #ifdef _OPENMP
            #pragma omp critical
            #endif
            {
                if (var > best_var) {
                    best_var = var;
                    best_vx = vx;
                    best_vy = vy;
                    // 保存最佳 IWE
                    if (var > variance_threshold_) {
                        last_iwe_ = local_iwe.clone();
                    }
                }
            }
    #ifndef _OPENMP
        }
    }
    #else
    }
    #endif
}

void CMaxEngine::fineSearch(const std::vector<dvs::Event>& events,
                            float center_vx, float center_vy, float range,
                            float& best_vx, float& best_vy, float& best_var) {
    cv::Mat iwe;
    
    float fine_step = range / fine_steps_;
    
    for (int i = -fine_steps_; i <= fine_steps_; ++i) {
        for (int j = -fine_steps_; j <= fine_steps_; ++j) {
            float vx = center_vx + i * fine_step;
            float vy = center_vy + j * fine_step;
            
            // 边界检查
            if (vx < vx_min_ || vx > vx_max_ || 
                vy < vy_min_ || vy > vy_max_) {
                continue;
            }
            
            float var = generateIWE(events, vx, vy, iwe);
            
            if (var > best_var) {
                best_var = var;
                best_vx = vx;
                best_vy = vy;
                last_iwe_ = iwe.clone();
            }
        }
    }
}

void CMaxEngine::getLastIWE(cv::Mat& out) const {
    last_iwe_.copyTo(out);
}

void CMaxEngine::getLastIWEColor(cv::Mat& out, int colormap) const {
    if (last_iwe_.empty()) {
        out = cv::Mat::zeros(H_, W_, CV_8UC3);
        return;
    }
    
    // 归一化到 0-255
    cv::Mat normalized;
    cv::normalize(last_iwe_, normalized, 0, 255, cv::NORM_MINMAX, CV_8U);
    
    // 增强对比度：使用直方图均衡化使 IWE 更清晰
    if (normalized.rows > 10 && normalized.cols > 10) {
        cv::Mat enhanced;
        cv::equalizeHist(normalized, enhanced);
        // 混合原始和增强后的图像
        cv::addWeighted(normalized, 0.3, enhanced, 0.7, 0, normalized);
    }
    
    // 应用颜色映射
    cv::applyColorMap(normalized, out, colormap);
}

void CMaxEngine::setSearchRange(float vx_min, float vx_max, 
                                float vy_min, float vy_max) {
    vx_min_ = vx_min;
    vx_max_ = vx_max;
    vy_min_ = vy_min;
    vy_max_ = vy_max;
}

void CMaxEngine::setGridSteps(int coarse_steps, int fine_steps) {
    coarse_steps_ = coarse_steps;
    fine_steps_ = fine_steps;
}

void CMaxEngine::setVarianceThreshold(float threshold) {
    variance_threshold_ = threshold;
}

void CMaxEngine::reset() {
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
    last_vx_ = 0;
    last_vy_ = 0;
    has_last_estimate_ = false;
}

void CMaxEngine::setHighPrecisionMode(bool enable) {
    high_precision_mode_ = enable;
}

void CMaxEngine::setMultiLevelParams(float coarse_range, int coarse_steps,
                                     float medium_range, int medium_steps,
                                     float fine_range, int fine_steps,
                                     bool enable_subpixel) {
    ml_coarse_range_ = coarse_range;
    ml_coarse_steps_ = coarse_steps;
    ml_medium_range_ = medium_range;
    ml_medium_steps_ = medium_steps;
    ml_fine_range_ = fine_range;
    ml_fine_steps_ = fine_steps;
    ml_enable_subpixel_ = enable_subpixel;
}

void CMaxEngine::multiLevelSearch(const std::vector<dvs::Event>& events,
                                  float& best_vx, float& best_vy, float& best_var) {
    best_vx = 0; best_vy = 0; best_var = 0;
    cv::Mat best_iwe;
    
    // ===== 第一层：大范围粗搜索 =====
    float coarse_step = (2.0f * ml_coarse_range_) / ml_coarse_steps_;
    float level1_vx = 0, level1_vy = 0, level1_var = 0;
    
    for (int i = 0; i <= ml_coarse_steps_; ++i) {
        for (int j = 0; j <= ml_coarse_steps_; ++j) {
            float vx = -ml_coarse_range_ + i * coarse_step;
            float vy = -ml_coarse_range_ + j * coarse_step;
            
            cv::Mat iwe;
            float var = generateIWE(events, vx, vy, iwe);
            
            if (var > level1_var) {
                level1_var = var;
                level1_vx = vx;
                level1_vy = vy;
            }
        }
    }
    
    // ===== 第二层：中等范围精搜索 =====
    float medium_step = (2.0f * ml_medium_range_) / ml_medium_steps_;
    float level2_vx = level1_vx, level2_vy = level1_vy, level2_var = level1_var;
    
    for (int i = 0; i <= ml_medium_steps_; ++i) {
        for (int j = 0; j <= ml_medium_steps_; ++j) {
            float vx = level1_vx - ml_medium_range_ + i * medium_step;
            float vy = level1_vy - ml_medium_range_ + j * medium_step;
            
            cv::Mat iwe;
            float var = generateIWE(events, vx, vy, iwe);
            
            if (var > level2_var) {
                level2_var = var;
                level2_vx = vx;
                level2_vy = vy;
            }
        }
    }
    
    // ===== 第三层：小范围极精搜索 =====
    float fine_step = (2.0f * ml_fine_range_) / ml_fine_steps_;
    float level3_vx = level2_vx, level3_vy = level2_vy, level3_var = level2_var;
    
    // 保存第三层的3x3邻域用于子像素插值
    float local_vars[3][3] = {{0}};
    float local_vx[3] = {0}, local_vy[3] = {0};
    int center_i = 1, center_j = 1;
    
    for (int i = 0; i <= ml_fine_steps_; ++i) {
        for (int j = 0; j <= ml_fine_steps_; ++j) {
            float vx = level2_vx - ml_fine_range_ + i * fine_step;
            float vy = level2_vy - ml_fine_range_ + j * fine_step;
            
            cv::Mat iwe;
            float var = generateIWE(events, vx, vy, iwe);
            
            if (var > level3_var) {
                level3_var = var;
                level3_vx = vx;
                level3_vy = vy;
                center_i = i;
                center_j = j;
                best_iwe = iwe.clone();
            }
            
            // 保存3x3邻域数据用于子像素插值
            if (ml_enable_subpixel_ && 
                i >= center_i - 1 && i <= center_i + 1 &&
                j >= center_j - 1 && j <= center_j + 1) {
                int li = i - (center_i - 1);
                int lj = j - (center_j - 1);
                if (li >= 0 && li < 3 && lj >= 0 && lj < 3) {
                    local_vars[li][lj] = var;
                    if (li == 1) local_vy[lj] = vy;
                    if (lj == 1) local_vx[li] = vx;
                }
            }
        }
    }
    
    // ===== 子像素插值（抛物线拟合）=====
    if (ml_enable_subpixel_) {
        // X方向插值
        if (center_i > 0 && center_i < ml_fine_steps_) {
            float v_left = local_vars[0][1];
            float v_center = local_vars[1][1];
            float v_right = local_vars[2][1];
            
            float denom = v_left - 2.0f * v_center + v_right;
            if (std::abs(denom) > 0.001f) {
                float offset = 0.5f * (v_left - v_right) / denom;
                if (std::abs(offset) < 1.0f) {
                    level3_vx += offset * fine_step;
                }
            }
        }
        
        // Y方向插值
        if (center_j > 0 && center_j < ml_fine_steps_) {
            float v_down = local_vars[1][0];
            float v_center = local_vars[1][1];
            float v_up = local_vars[1][2];
            
            float denom = v_down - 2.0f * v_center + v_up;
            if (std::abs(denom) > 0.001f) {
                float offset = 0.5f * (v_down - v_up) / denom;
                if (std::abs(offset) < 1.0f) {
                    level3_vy += offset * fine_step;
                }
            }
        }
    }
    
    // 保存最佳结果
    best_vx = level3_vx;
    best_vy = level3_vy;
    best_var = level3_var;
    
    // 更新最佳IWE
    if (!best_iwe.empty() && best_var > variance_threshold_) {
        last_iwe_ = best_iwe.clone();
    }
}

} // namespace cmax
