#include "cmax_engine_opencl.h"
#include <iostream>
#include <cmath>
#include <algorithm>

namespace cmax {

CMaxEngineOpenCL::CMaxEngineOpenCL(int img_width, int img_height,
                                     float vx_min, float vx_max,
                                     float vy_min, float vy_max,
                                     int coarse_steps, int fine_steps)
    : W_(img_width), H_(img_height),
      vx_min_(vx_min), vx_max_(vx_max),
      vy_min_(vy_min), vy_max_(vy_max),
      coarse_steps_(coarse_steps), fine_steps_(fine_steps),
      variance_threshold_(0.1f),
      last_vx_(0), last_vy_(0), has_last_estimate_(false),
      initialized_(false)
{
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
    
    // Try to initialize (stub - always fails, uses CPU)
    if (!initialize()) {
        std::cout << "[OpenCL] GPU acceleration not available, using optimized CPU fallback\n";
    }
}

CMaxEngineOpenCL::~CMaxEngineOpenCL() = default;

bool CMaxEngineOpenCL::initialize() {
#if OPENCL_AVAILABLE
    // OpenCL initialization code would go here
    // Requires OpenCL SDK to be installed
    return false;  // Stub - not implemented
#else
    std::cout << "[OpenCL] OpenCL support not compiled in. To enable:\n";
    std::cout << "  1. Install Intel/NVIDIA/AMD OpenCL SDK\n";
    std::cout << "  2. Set OPENCL_AVAILABLE=1 in cmax_engine_opencl.h\n";
    std::cout << "  3. Add OpenCL include/lib paths to project\n";
    return false;
#endif
}

dvs::MotionEstimate CMaxEngineOpenCL::estimate(const std::vector<dvs::Event>& events) {
    // Always use CPU fallback
    return estimateCPU(events);
}

dvs::MotionEstimate CMaxEngineOpenCL::estimateCPU(const std::vector<dvs::Event>& events) {
    dvs::MotionEstimate result;
    
    if (events.empty()) {
        result.valid = false;
        return result;
    }
    
    // ===== 粗网格搜索 =====
    float coarse_vx = 0, coarse_vy = 0, coarse_var = 0;
    coarseSearchCPU(events, coarse_vx, coarse_vy, coarse_var);
    
    // ===== 细网格搜索 =====
    float coarse_step_x = (vx_max_ - vx_min_) / coarse_steps_;
    float coarse_step_y = (vy_max_ - vy_min_) / coarse_steps_;
    float fine_range = std::max(coarse_step_x, coarse_step_y);
    
    float best_vx = coarse_vx, best_vy = coarse_vy, best_var = coarse_var;
    fineSearchCPU(events, coarse_vx, coarse_vy, fine_range,
                  best_vx, best_vy, best_var);
    
    // 填充结果
    result.vx_pps = best_vx;
    result.vy_pps = best_vy;
    result.variance = best_var;
    result.timestamp = events.back().timestamp;
    result.valid = (best_var > variance_threshold_);
    
    if (result.valid) {
        last_vx_ = best_vx;
        last_vy_ = best_vy;
        has_last_estimate_ = true;
    }
    
    return result;
}

void CMaxEngineOpenCL::coarseSearchCPU(const std::vector<dvs::Event>& events,
                                         float& best_vx, float& best_vy, float& best_var) {
    best_vx = 0;
    best_vy = 0;
    best_var = 0;
    
    cv::Mat iwe;
    
    float vx_step = (vx_max_ - vx_min_) / coarse_steps_;
    float vy_step = (vy_max_ - vy_min_) / coarse_steps_;
    
    for (int i = 0; i <= coarse_steps_; ++i) {
        for (int j = 0; j <= coarse_steps_; ++j) {
            float vx = vx_min_ + i * vx_step;
            float vy = vy_min_ + j * vy_step;
            
            float var = generateIWE(events, vx, vy, iwe);
            
            if (var > best_var) {
                best_var = var;
                best_vx = vx;
                best_vy = vy;
                
                if (var > variance_threshold_) {
                    iwe.copyTo(last_iwe_);
                }
            }
        }
    }
}

void CMaxEngineOpenCL::fineSearchCPU(const std::vector<dvs::Event>& events,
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
                iwe.copyTo(last_iwe_);
            }
        }
    }
}

float CMaxEngineOpenCL::generateIWE(const std::vector<dvs::Event>& events,
                                       float vx, float vy, cv::Mat& iwe) const {
    iwe = cv::Mat::zeros(H_, W_, CV_32F);
    
    if (events.empty()) return 0.0f;
    
    uint64_t t_ref = events.front().timestamp;
    
    for (const auto& e : events) {
        float dt = static_cast<float>(e.timestamp - t_ref) * 1e-6f;
        float x_proj = static_cast<float>(e.x) - vx * dt;
        float y_proj = static_cast<float>(e.y) - vy * dt;
        bilinearAccumulate(iwe, x_proj, y_proj, 1.0f);
    }
    
    cv::Scalar mean, stddev;
    cv::meanStdDev(iwe, mean, stddev);
    return static_cast<float>(stddev[0] * stddev[0]);
}

void CMaxEngineOpenCL::bilinearAccumulate(cv::Mat& iwe, float x, float y, float weight) const {
    int x0 = static_cast<int>(std::floor(x));
    int y0 = static_cast<int>(std::floor(y));
    
    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);
    
    if (x0 < 0 || x0 >= W_ - 1 || y0 < 0 || y0 >= H_ - 1) return;
    
    float w00 = (1.0f - fx) * (1.0f - fy) * weight;
    float w01 = (1.0f - fx) * fy * weight;
    float w10 = fx * (1.0f - fy) * weight;
    float w11 = fx * fy * weight;
    
    iwe.at<float>(y0, x0) += w00;
    iwe.at<float>(y0 + 1, x0) += w01;
    iwe.at<float>(y0, x0 + 1) += w10;
    iwe.at<float>(y0 + 1, x0 + 1) += w11;
}

void CMaxEngineOpenCL::getLastIWE(cv::Mat& out) const {
    last_iwe_.copyTo(out);
}

void CMaxEngineOpenCL::getLastIWEColor(cv::Mat& out, int colormap) const {
    if (last_iwe_.empty()) {
        out = cv::Mat::zeros(H_, W_, CV_8UC3);
        return;
    }
    
    cv::Mat normalized;
    cv::normalize(last_iwe_, normalized, 0, 255, cv::NORM_MINMAX, CV_8U);
    
    // 增强对比度：使用直方图均衡化使 IWE 更清晰
    if (normalized.rows > 10 && normalized.cols > 10) {
        cv::Mat enhanced;
        cv::equalizeHist(normalized, enhanced);
        cv::addWeighted(normalized, 0.3, enhanced, 0.7, 0, normalized);
    }
    
    cv::applyColorMap(normalized, out, colormap);
}

void CMaxEngineOpenCL::setSearchRange(float vx_min, float vx_max, 
                                        float vy_min, float vy_max) {
    vx_min_ = vx_min;
    vx_max_ = vx_max;
    vy_min_ = vy_min;
    vy_max_ = vy_max;
}

void CMaxEngineOpenCL::setGridSteps(int coarse_steps, int fine_steps) {
    coarse_steps_ = coarse_steps;
    fine_steps_ = fine_steps;
}

void CMaxEngineOpenCL::setVarianceThreshold(float threshold) {
    variance_threshold_ = threshold;
}

void CMaxEngineOpenCL::reset() {
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
    last_vx_ = 0;
    last_vy_ = 0;
    has_last_estimate_ = false;
}

} // namespace cmax
