#include "cmax_engine_ceres.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include <opencv2/imgproc.hpp>

namespace cmax {

CMaxEngineCeres::CMaxEngineCeres(int img_width, int img_height,
                                   float vx_min, float vx_max,
                                   float vy_min, float vy_max)
    : W_(img_width), H_(img_height),
      vx_min_(vx_min), vx_max_(vx_max),
      vy_min_(vy_min), vy_max_(vy_max),
      variance_threshold_(0.1f),
      max_iterations_(50), tolerance_(1e-6),
      fast_mode_(true), downsample_factor_(2), max_events_(0),
      last_vx_(0), last_vy_(0), has_last_estimate_(false)
{
    last_iwe_full_ = cv::Mat::zeros(H_, W_, CV_32F);
    // 降低方差阈值，让更多结果被接受
    variance_threshold_ = 0.001f;  // 从 0.1f 降低到 0.001f
}

CMaxEngineCeres::~CMaxEngineCeres() = default;

dvs::MotionEstimate CMaxEngineCeres::estimate(const std::vector<dvs::Event>& events) {
    dvs::MotionEstimate result;
    
    if (events.empty()) {
        result.valid = false;
        return result;
    }
    
    // 使用多起点梯度优化
    float best_vx = 0, best_vy = 0, best_var = 0;
    
    bool success = multiStartOptimization(events, best_vx, best_vy, best_var);
    
    // 输出诊断信息
    std::cout << "[Ceres] Final: success=" << success 
              << ", vx=" << best_vx << ", vy=" << best_vy 
              << ", var=" << best_var << ", threshold=" << variance_threshold_ << std::endl;
    
    // 修改：即使方差低也返回速度（可能运动较弱），但标记为低置信度
    if (!success) {
        // 完全失败才返回无效
        result.valid = false;
        result.vx_pps = 0;
        result.vy_pps = 0;
        result.variance = best_var;
        result.timestamp = events.back().timestamp;
        std::cout << "[Ceres] FAILED: Optimization failed completely" << std::endl;
        return result;
    }
    
    // 即使方差低于阈值，也返回结果（可能只是弱运动或场景对比度低）
    result.vx_pps = best_vx;
    result.vy_pps = best_vy;
    result.variance = best_var;
    result.timestamp = events.back().timestamp;
    // 方差高于阈值才算"高置信度"有效，否则为"低置信度"但仍返回速度
    result.valid = (best_var >= variance_threshold_);
    
    if (!result.valid) {
        std::cout << "[Ceres] WARNING: Low variance (" << best_var << " < " 
                  << variance_threshold_ << "), returning velocity but marking as low confidence" << std::endl;
    }
    
    // 保存最后一次估计（即使低置信度也保存，保持连续性）
    last_vx_ = best_vx;
    last_vy_ = best_vy;
    has_last_estimate_ = true;
    
    return result;
}

bool CMaxEngineCeres::multiStartOptimization(const std::vector<dvs::Event>& events,
                                               float& best_vx, float& best_vy, float& best_var) {
    best_var = 0;
    
    if (events.empty()) {
        std::cout << "[Ceres] ERROR: No events to process!" << std::endl;
        return false;
    }
    
    // 输出事件统计
    uint64_t dt_total = events.back().timestamp - events.front().timestamp;
    float dt_seconds = dt_total * 1e-6f;
    std::cout << "[Ceres] Processing " << events.size() << " events, time span: " 
              << dt_seconds << "s" << std::endl;
    std::cout << "[Ceres] Search range: vx[" << vx_min_ << ", " << vx_max_ 
              << "], vy[" << vy_min_ << ", " << vy_max_ << "]" << std::endl;

    // 策略：先用极稀疏网格找到好的起点，然后用梯度优化细化
    cv::Mat iwe;

    // Step 1: 密集网格搜索（5x5 = 25 个点）确保找到好的起点
    float coarse_vx = 0, coarse_vy = 0, coarse_var = 0;
    
    // 输出前几个事件用于调试
    std::cout << "[Ceres] First 3 events: ";
    for (size_t i = 0; i < std::min(size_t(3), events.size()); ++i) {
        std::cout << "(" << events[i].x << "," << events[i].y << "@" 
                  << events[i].timestamp << ") ";
    }
    std::cout << std::endl;

    // Step 1: 密集网格搜索（25 个点）
    const int grid_size = 5;  // 5x5 网格，更密集的初始搜索
    std::vector<std::tuple<float, float, float>> all_results;  // vx, vy, var
    
    for (int idx = 0; idx < grid_size * grid_size; ++idx) {
        int i = idx / grid_size;
        int j = idx % grid_size;
        // 均匀分布在整个搜索空间
        float vx = vx_min_ + i * (vx_max_ - vx_min_) / (grid_size - 1);
        float vy = vy_min_ + j * (vy_max_ - vy_min_) / (grid_size - 1);

        cv::Mat local_iwe;
        float var = generateIWE(events, vx, vy, local_iwe);
        
        all_results.push_back({vx, vy, var});

        if (var > coarse_var) {
            coarse_var = var;
            coarse_vx = vx;
            coarse_vy = vy;
        }
    }
    
    // 输出所有网格点的结果用于调试
    std::cout << "[Ceres] Grid search results (top 5):" << std::endl;
    std::sort(all_results.begin(), all_results.end(), 
              [](const auto& a, const auto& b) { return std::get<2>(a) > std::get<2>(b); });
    for (int i = 0; i < std::min(5, (int)all_results.size()); ++i) {
        std::cout << "  [" << i << "] vx=" << std::get<0>(all_results[i])
                  << ", vy=" << std::get<1>(all_results[i])
                  << ", var=" << std::get<2>(all_results[i]) << std::endl;
    }
    
    std::cout << "[Ceres] Best coarse: vx=" << coarse_vx << ", vy=" << coarse_vy 
              << ", var=" << coarse_var << std::endl;

    // Step 2: 从最佳粗网格点进行快速梯度上升
    float opt_vx = coarse_vx, opt_vy = coarse_vy, opt_var = coarse_var;

    // 简化的梯度上升（最多10次迭代）
    float learning_rate = std::max(vx_max_ - vx_min_, vy_max_ - vy_min_) * 0.1f;
    float prev_var = opt_var;
    int no_improve_count = 0;

    for (int iter = 0; iter < 10 && learning_rate > 0.1f; ++iter) {
        // 计算梯度（使用有限差分，但只评估2个额外点）
        float var_dx = generateIWE(events, opt_vx + learning_rate, opt_vy, iwe);
        float var_dy = generateIWE(events, opt_vx, opt_vy + learning_rate, iwe);

        // 确定最佳方向
        float dx = (var_dx > opt_var) ? learning_rate : 0;
        float dy = (var_dy > opt_var) ? learning_rate : 0;

        // 如果两个方向都有改进，尝试对角线
        if (dx != 0 && dy != 0) {
            float var_diag = generateIWE(events, opt_vx + learning_rate, opt_vy + learning_rate, iwe);
            if (var_diag > std::max(var_dx, var_dy)) {
                opt_vx += learning_rate;
                opt_vy += learning_rate;
                opt_var = var_diag;
            } else if (var_dx > var_dy) {
                opt_vx += learning_rate;
                opt_var = var_dx;
            } else {
                opt_vy += learning_rate;
                opt_var = var_dy;
            }
        } else if (dx != 0) {
            opt_vx += learning_rate;
            opt_var = var_dx;
        } else if (dy != 0) {
            opt_vy += learning_rate;
            opt_var = var_dy;
        }

        // 边界检查
        opt_vx = std::max(vx_min_, std::min(vx_max_, opt_vx));
        opt_vy = std::max(vy_min_, std::min(vy_max_, opt_vy));

        // 检查改进
        if (opt_var > prev_var * 1.001f) {  // 需要至少 0.1% 改进
            prev_var = opt_var;
            no_improve_count = 0;
        } else {
            no_improve_count++;
            if (no_improve_count >= 2) {
                learning_rate *= 0.5f;  // 减少步长
                no_improve_count = 0;
            }
        }
    }

    // Step 3: 如果之前有成功的估计，也在那附近搜索（连续性）
    if (has_last_estimate_) {
        float var_last = generateIWE(events, last_vx_, last_vy_, iwe);
        if (var_last > opt_var * 0.9f) {  // 如果之前的结果还不错
            // 在上一帧结果附近快速搜索
            float local_var = var_last;
            float local_vx = last_vx_;
            float local_vy = last_vy_;

            // 小范围搜索
            float search_range = std::max(vx_max_ - vx_min_, vy_max_ - vy_min_) * 0.05f;
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dy = -1; dy <= 1; ++dy) {
                    if (dx == 0 && dy == 0) continue;
                    float var = generateIWE(events, last_vx_ + dx * search_range,
                                           last_vy_ + dy * search_range, iwe);
                    if (var > local_var) {
                        local_var = var;
                        local_vx = last_vx_ + dx * search_range;
                        local_vy = last_vy_ + dy * search_range;
                    }
                }
            }

            if (local_var > opt_var) {
                opt_var = local_var;
                opt_vx = local_vx;
                opt_vy = local_vy;
            }
        }
    }

    // 最终评估和保存
    // 快速模式下：先用降采样找到最优速度，然后用全尺寸计算最终 IWE
    bool saved_fast_mode = fast_mode_;
    fast_mode_ = false;  // 临时关闭快速模式以获得全尺寸 IWE
    best_var = generateIWE(events, opt_vx, opt_vy, last_iwe_full_);
    fast_mode_ = saved_fast_mode;  // 恢复快速模式设置

    best_vx = opt_vx;
    best_vy = opt_vy;

    // Debug: 检查 IWE 生成结果
    if (!events.empty()) {
        double min_val, max_val;
        cv::minMaxLoc(last_iwe_full_, &min_val, &max_val);
        std::cout << "[Ceres] Events: " << events.size() 
                  << ", Best speed: (" << best_vx << ", " << best_vy << ")"
                  << ", Variance: " << best_var
                  << ", IWE range: [" << min_val << ", " << max_val << "]"
                  << std::endl;
    }

    return best_var > 0;
}

// 简化的梯度上升 - 实际上已内联到 multiStartOptimization 中
bool CMaxEngineCeres::gradientAscent(const std::vector<dvs::Event>& events,
                                        float init_vx, float init_vy,
                                        float& best_vx, float& best_vy, float& best_var) {
    // 快速简化版本：只进行 3-5 次粗略搜索
    cv::Mat iwe;
    float var = generateIWE(events, init_vx, init_vy, iwe);

    // 快速 3x3 局部搜索
    float search_step = std::max(vx_max_ - vx_min_, vy_max_ - vy_min_) * 0.05f;
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            float var_test = generateIWE(events,
                                        init_vx + dx * search_step,
                                        init_vy + dy * search_step, iwe);
            if (var_test > var) {
                var = var_test;
                best_vx = init_vx + dx * search_step;
                best_vy = init_vy + dy * search_step;
            }
        }
    }

    best_var = var;
    return var > 0;
}

void CMaxEngineCeres::computeVarianceAndGradient(const std::vector<dvs::Event>& events,
                                                   float vx, float vy,
                                                   float& variance, float& grad_vx, float& grad_vy) {
    cv::Mat iwe;
    variance = generateIWE(events, vx, vy, iwe);
    // 简化：不再计算精确梯度，使用上面的局部搜索代替
    grad_vx = 0;
    grad_vy = 0;
}

float CMaxEngineCeres::generateIWE(const std::vector<dvs::Event>& events,
                                     float vx, float vy, cv::Mat& iwe) const {
    // 快速模式：使用降采样的 IWE
    int W = fast_mode_ ? (W_ / downsample_factor_) : W_;
    int H = fast_mode_ ? (H_ / downsample_factor_) : H_;
    float scale = fast_mode_ ? static_cast<float>(downsample_factor_) : 1.0f;

    iwe = cv::Mat::zeros(H, W, CV_32F);

    if (events.empty()) return 0.0f;

    // 事件采样（如果事件太多）
    size_t step = 1;
    if (max_events_ > 0 && events.size() > static_cast<size_t>(max_events_)) {
        step = events.size() / max_events_;
    }

    uint64_t t_ref = events.front().timestamp;
    
    // 统计投影后的范围（用于调试）
    float min_x_proj = 1e10f, max_x_proj = -1e10f;
    float min_y_proj = 1e10f, max_y_proj = -1e10f;
    int valid_points = 0;

    for (size_t idx = 0; idx < events.size(); idx += step) {
        const auto& e = events[idx];
        float dt = static_cast<float>(e.timestamp - t_ref) * 1e-6f;
        float x_proj = (static_cast<float>(e.x) - vx * dt) / scale;
        float y_proj = (static_cast<float>(e.y) - vy * dt) / scale;
        
        // 记录投影范围
        min_x_proj = std::min(min_x_proj, x_proj);
        max_x_proj = std::max(max_x_proj, x_proj);
        min_y_proj = std::min(min_y_proj, y_proj);
        max_y_proj = std::max(max_y_proj, y_proj);
        
        bilinearAccumulate(iwe, x_proj, y_proj, 1.0f);
        valid_points++;
    }

    cv::Scalar mean, stddev;
    cv::meanStdDev(iwe, mean, stddev);
    float variance = static_cast<float>(stddev[0] * stddev[0]);
    
    // Debug output for extreme cases (vx=0, vy=0 or high variance)
    static int debug_counter = 0;
    if (debug_counter++ % 100 == 0 || (std::abs(vx) < 0.1f && std::abs(vy) < 0.1f) || variance > 10.0f) {
        double min_val, max_val;
        cv::minMaxLoc(iwe, &min_val, &max_val);
        std::cout << "[IWE] vx=" << vx << ", vy=" << vy 
                  << ", var=" << variance 
                  << ", proj_range: x[" << min_x_proj << ", " << max_x_proj 
                  << "], y[" << min_y_proj << ", " << max_y_proj << "]"
                  << ", IWE_range: [" << min_val << ", " << max_val << "]"
                  << std::endl;
    }
    
    return variance;
}

void CMaxEngineCeres::bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const {
    int x0 = static_cast<int>(std::floor(x));
    int y0 = static_cast<int>(std::floor(y));

    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);

    int W = iwe.cols;
    int H = iwe.rows;

    if (x0 < 0 || x0 >= W - 1 || y0 < 0 || y0 >= H - 1) return;

    float w00 = (1.0f - fx) * (1.0f - fy) * weight;
    float w01 = (1.0f - fx) * fy * weight;
    float w10 = fx * (1.0f - fy) * weight;
    float w11 = fx * fy * weight;

    iwe.at<float>(y0, x0) += w00;
    iwe.at<float>(y0 + 1, x0) += w01;
    iwe.at<float>(y0, x0 + 1) += w10;
    iwe.at<float>(y0 + 1, x0 + 1) += w11;
}

void CMaxEngineCeres::getLastIWE(cv::Mat& out) const {
    last_iwe_full_.copyTo(out);
}

void CMaxEngineCeres::getLastIWEColor(cv::Mat& out, int colormap) const {
    // 使用全尺寸 IWE 用于显示
    if (last_iwe_full_.empty()) {
        out = cv::Mat::zeros(H_, W_, CV_8UC3);
        cv::putText(out, "IWE Empty", cv::Point(W_/2 - 50, H_/2),
                    cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(128, 128, 128), 2);
        return;
    }

    // 检查 IWE 是否有效（有非零值）
    double min_val, max_val;
    cv::minMaxLoc(last_iwe_full_, &min_val, &max_val);
    
    if (max_val < 1e-6) {
        // IWE 几乎全零，显示警告
        out = cv::Mat::zeros(H_, W_, CV_8UC3);
        cv::putText(out, "IWE All Zero", cv::Point(W_/2 - 60, H_/2),
                    cv::FONT_HERSHEY_SIMPLEX, 1.0, cv::Scalar(128, 128, 128), 2);
        return;
    }

    cv::Mat normalized;
    cv::normalize(last_iwe_full_, normalized, 0, 255, cv::NORM_MINMAX, CV_8U);
    
    // 如果对比度太低，增强显示
    if (max_val - min_val < 10.0) {
        // 低对比度：使用更强的增强
        cv::Mat enhanced;
        cv::equalizeHist(normalized, enhanced);
        cv::addWeighted(normalized, 0.2, enhanced, 0.8, 0, normalized);
        
        // 添加低对比度标记
        cv::putText(normalized, "Low Contrast", cv::Point(10, 30),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(200), 1);
    } else {
        // 正常对比度：适度增强
        if (normalized.rows > 10 && normalized.cols > 10) {
            cv::Mat enhanced;
            cv::equalizeHist(normalized, enhanced);
            cv::addWeighted(normalized, 0.5, enhanced, 0.5, 0, normalized);
        }
    }
    
    cv::applyColorMap(normalized, out, colormap);
}

void CMaxEngineCeres::setSearchRange(float vx_min, float vx_max, 
                                        float vy_min, float vy_max) {
    vx_min_ = vx_min;
    vx_max_ = vx_max;
    vy_min_ = vy_min;
    vy_max_ = vy_max;
}

void CMaxEngineCeres::setVarianceThreshold(float threshold) {
    variance_threshold_ = threshold;
}

void CMaxEngineCeres::setOptimizationParams(int max_iterations, double tolerance) {
    max_iterations_ = max_iterations;
    tolerance_ = tolerance;
}

void CMaxEngineCeres::setFastMode(bool enabled, int downsample_factor) {
    fast_mode_ = enabled;
    downsample_factor_ = std::max(1, downsample_factor);
}

void CMaxEngineCeres::setMaxEvents(int max_events) {
    max_events_ = max_events;
}

void CMaxEngineCeres::reset() {
    last_iwe_full_ = cv::Mat::zeros(H_, W_, CV_32F);
    last_iwe_ds_ = cv::Mat::zeros(H_ / downsample_factor_, W_ / downsample_factor_, CV_32F);
    last_vx_ = 0;
    last_vy_ = 0;
    has_last_estimate_ = false;
}

} // namespace cmax
