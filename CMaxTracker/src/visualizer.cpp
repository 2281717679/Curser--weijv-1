#include "visualizer.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <iomanip>
#include <sstream>

namespace viz {

Visualizer::Visualizer(int img_width, int img_height)
    : W_(img_width), H_(img_height),
      scale_um_per_px_(2.0f),
      speed_min_(0), speed_max_(1000)
{
    // Initialize canvas
    raw_canvas_ = cv::Mat::zeros(H_, W_, CV_8UC3);
    iwe_display_ = cv::Mat::zeros(400, 640, CV_8UC3);
    
    // Create windows
    cv::namedWindow(WIN_RAW, cv::WINDOW_NORMAL);
    cv::namedWindow(WIN_IWE, cv::WINDOW_NORMAL);
    cv::namedWindow(WIN_DATA, cv::WINDOW_NORMAL);
    
    // Resize windows
    cv::resizeWindow(WIN_RAW, 640, 400);
    cv::resizeWindow(WIN_IWE, 640, 400);
    cv::resizeWindow(WIN_DATA, 900, 400);
}

void Visualizer::updateRawEvents(const std::vector<dvs::Event>& events, 
                                  float decay_factor) {
    // Decay old pixels
    raw_canvas_ = raw_canvas_ * decay_factor;
    
    // Draw new events
    for (const auto& e : events) {
        if (e.x >= W_ || e.y >= H_) continue;
        
        // Color coding: ON=green(brighten), OFF=red(darken)
        // BGR format: Blue-Green-Red
        cv::Scalar color = (e.polarity > 0) ? 
            cv::Scalar(0, 255, 0) :    // ON: bright green
            cv::Scalar(0, 0, 255);      // OFF: red
        
        cv::circle(raw_canvas_, cv::Point(e.x, e.y), 2, color, -1);
    }
}

void Visualizer::updateIWE(const cv::Mat& iwe_image, 
                           float vx, float vy, float variance) {
    // Convert IWE to color display
    if (iwe_image.channels() == 1) {
        // Single channel to color
        cv::Mat normalized;
        double min_val, max_val;
        cv::minMaxLoc(iwe_image, &min_val, &max_val);
        
        if (max_val > min_val) {
            cv::convertScaleAbs(iwe_image, normalized, 255.0 / (max_val - min_val), 
                               -min_val * 255.0 / (max_val - min_val));
        } else {
            normalized = cv::Mat::zeros(iwe_image.size(), CV_8U);
        }
        
        cv::applyColorMap(normalized, iwe_display_, cv::COLORMAP_JET);
    } else {
        iwe_image.copyTo(iwe_display_);
    }
    
    // Resize
    cv::resize(iwe_display_, iwe_display_, cv::Size(640, 400));
    
    // Overlay info
    std::stringstream ss;
    ss << std::fixed << std::setprecision(2);
    ss << "vx: " << vx << " px/s, vy: " << vy << " px/s";
    cv::putText(iwe_display_, ss.str(), cv::Point(10, 30),
                cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(255, 255, 255), 2);
    
    ss.str("");
    ss << "Variance: " << variance;
    cv::putText(iwe_display_, ss.str(), cv::Point(10, 60),
                cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(255, 255, 255), 2);
}

void Visualizer::updateMotionData(const dvs::MotionSample& sample) {
    history_.push_back(sample);
    
    // Limit history length
    while (history_.size() > MAX_HISTORY) {
        history_.pop_front();
    }
    
    // Auto adjust speed range
    if (sample.speed_pps > speed_max_) {
        speed_max_ = sample.speed_pps * 1.2f;
    }
}

int Visualizer::render() {
    renderRawEvents();
    renderIWE(0, 0, 0);  // 参数在 updateIWE 时已设置
    renderDataAnalysis();
    
    return cv::waitKey(1);
}

void Visualizer::renderRawEvents() {
    cv::Mat display;
    cv::resize(raw_canvas_, display, cv::Size(640, 400));
    
    // Add title
    cv::putText(display, "Raw Events", cv::Point(10, 30),
                cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(0, 255, 0), 2);
    
    cv::imshow(WIN_RAW, display);
}

void Visualizer::renderIWE(float vx, float vy, float variance) {
    // iwe_display_ already updated in updateIWE
    cv::imshow(WIN_IWE, iwe_display_);
}

// 绘制X轴位移
void Visualizer::drawXDisplacementCurve(cv::Mat& canvas, const cv::Rect& roi) {
    if (history_.size() < 2) return;
    
    // Title
    cv::putText(canvas, "X Displacement (px)", cv::Point(roi.x + 5, roi.y - 5),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 200, 255), 1);
    
    // 绘制坐标轴
    int center_y = roi.y + roi.height / 2;
    cv::line(canvas, cv::Point(roi.x, center_y), cv::Point(roi.x + roi.width, center_y), 
             cv::Scalar(150, 150, 150), 1);
    cv::line(canvas, cv::Point(roi.x, roi.y), cv::Point(roi.x, roi.y + roi.height), 
             cv::Scalar(150, 150, 150), 1);
    
    // 找到范围
    float min_x = 0, max_x = 0;
    for (const auto& s : history_) {
        min_x = std::min(min_x, s.displacement_x);
        max_x = std::max(max_x, s.displacement_x);
    }
    float range = std::max(std::abs(min_x), std::abs(max_x));
    range = std::max(range, 1.0f);
    
    // 绘制曲线
    float t_min = history_.front().time_s;
    float t_max = history_.back().time_s;
    float t_range = std::max(t_max - t_min, 0.001f);
    
    cv::Point prev_point;
    for (size_t i = 0; i < history_.size(); ++i) {
        const auto& s = history_[i];
        int x = roi.x + static_cast<int>((s.time_s - t_min) / t_range * roi.width);
        int y = center_y - static_cast<int>((s.displacement_x / scale_um_per_px_) / range * roi.height * 0.4);
        
        if (i > 0) {
            cv::line(canvas, prev_point, cv::Point(x, y), cv::Scalar(255, 255, 0), 2);
        }
        prev_point = cv::Point(x, y);
    }
    
    // Show current value
    if (!history_.empty()) {
        std::stringstream ss;
        ss << std::fixed << std::setprecision(2) << history_.back().displacement_x << " px";
        cv::putText(canvas, ss.str(), cv::Point(roi.x + roi.width - 100, roi.y + 20),
                    cv::FONT_HERSHEY_SIMPLEX, 0.4, cv::Scalar(255, 255, 0), 1);
    }
}

// 绘制Y轴位移
void Visualizer::drawYDisplacementCurve(cv::Mat& canvas, const cv::Rect& roi) {
    if (history_.size() < 2) return;
    
    // Title
    cv::putText(canvas, "Y Displacement (px)", cv::Point(roi.x + 5, roi.y - 5),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 200), 1);
    
    // 绘制坐标轴
    int center_y = roi.y + roi.height / 2;
    cv::line(canvas, cv::Point(roi.x, center_y), cv::Point(roi.x + roi.width, center_y), 
             cv::Scalar(150, 150, 150), 1);
    cv::line(canvas, cv::Point(roi.x, roi.y), cv::Point(roi.x, roi.y + roi.height), 
             cv::Scalar(150, 150, 150), 1);
    
    // 找到范围
    float min_y = 0, max_y = 0;
    for (const auto& s : history_) {
        min_y = std::min(min_y, s.displacement_y);
        max_y = std::max(max_y, s.displacement_y);
    }
    float range = std::max(std::abs(min_y), std::abs(max_y));
    range = std::max(range, 1.0f);
    
    // 绘制曲线
    float t_min = history_.front().time_s;
    float t_max = history_.back().time_s;
    float t_range = std::max(t_max - t_min, 0.001f);
    
    cv::Point prev_point;
    for (size_t i = 0; i < history_.size(); ++i) {
        const auto& s = history_[i];
        int x = roi.x + static_cast<int>((s.time_s - t_min) / t_range * roi.width);
        int y = center_y - static_cast<int>((s.displacement_y / scale_um_per_px_) / range * roi.height * 0.4);
        
        if (i > 0) {
            cv::line(canvas, prev_point, cv::Point(x, y), cv::Scalar(0, 255, 100), 2);
        }
        prev_point = cv::Point(x, y);
    }
    
    // Show current value
    if (!history_.empty()) {
        std::stringstream ss;
        ss << std::fixed << std::setprecision(2) << history_.back().displacement_y << " px";
        cv::putText(canvas, ss.str(), cv::Point(roi.x + roi.width - 100, roi.y + 20),
                    cv::FONT_HERSHEY_SIMPLEX, 0.4, cv::Scalar(0, 255, 100), 1);
    }
}

void Visualizer::renderDataAnalysis() {
    // Create data canvas - 5画面布局: 2行3列，中间放轨迹
    cv::Mat canvas(800, 1200, CV_8UC3, cv::Scalar(30, 30, 30));
    
    // 分割线
    cv::line(canvas, cv::Point(400, 0), cv::Point(400, 400), cv::Scalar(100, 100, 100), 1);
    cv::line(canvas, cv::Point(800, 0), cv::Point(800, 400), cv::Scalar(100, 100, 100), 1);
    cv::line(canvas, cv::Point(0, 400), cv::Point(1200, 400), cv::Scalar(100, 100, 100), 1);
    
    // 第一行: 原画面区域 (占2个格子) | 轨迹
    // 第二行: X位移 | 空 | Y位移
    
    // Three regions
    drawSpeedCurve(canvas, cv::Rect(10, 30, 380, 340));  // 暂时保留速度曲线，可以改为其他显示
    drawXDisplacementCurve(canvas, cv::Rect(10, 430, 380, 340));
    drawYDisplacementCurve(canvas, cv::Rect(810, 430, 380, 340));
    drawTrajectory(canvas, cv::Rect(410, 30, 380, 340));
    drawTrajectory(canvas, cv::Rect(410, 430, 380, 340));  // 底部中间可以显示其他数据
    
    // 创建5个窗口显示
    cv::Mat raw_win = raw_canvas_.clone();
    cv::resize(raw_win, raw_win, cv::Size(640, 400));
    cv::putText(raw_win, "Raw Events", cv::Point(10, 30),
                cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(0, 255, 0), 2);
    
    cv::imshow(WIN_RAW, raw_win);
    cv::imshow(WIN_IWE, iwe_display_);
    cv::imshow(WIN_DATA, canvas);
}

void Visualizer::drawSpeedCurve(cv::Mat& canvas, const cv::Rect& roi) {
    if (history_.size() < 2) return;
    
    // Axes
    cv::line(canvas, 
             cv::Point(roi.x, roi.y + roi.height),
             cv::Point(roi.x + roi.width, roi.y + roi.height),
             cv::Scalar(150, 150, 150), 1);
    cv::line(canvas,
             cv::Point(roi.x, roi.y),
             cv::Point(roi.x, roi.y + roi.height),
             cv::Scalar(150, 150, 150), 1);
    
    // Draw speed curve
    float t_min = history_.front().time_s;
    float t_max = history_.back().time_s;
    float t_range = std::max(t_max - t_min, 0.001f);
    
    for (size_t i = 1; i < history_.size(); ++i) {
        const auto& s1 = history_[i-1];
        const auto& s2 = history_[i];
        
        int x1 = roi.x + static_cast<int>((s1.time_s - t_min) / t_range * roi.width);
        int y1 = roi.y + roi.height - static_cast<int>(s1.speed_pps / speed_max_ * roi.height * 0.8);
        int x2 = roi.x + static_cast<int>((s2.time_s - t_min) / t_range * roi.width);
        int y2 = roi.y + roi.height - static_cast<int>(s2.speed_pps / speed_max_ * roi.height * 0.8);
        
        cv::line(canvas, cv::Point(x1, y1), cv::Point(x2, y2),
                 cv::Scalar(0, 255, 0), 1);
    }
    
    // Current value
    if (!history_.empty()) {
        std::stringstream ss;
        ss << std::fixed << std::setprecision(1) << history_.back().speed_pps;
        cv::putText(canvas, ss.str() + " px/s", 
                    cv::Point(roi.x + 5, roi.y + 20),
                    cv::FONT_HERSHEY_SIMPLEX, 0.4, cv::Scalar(0, 255, 0), 1);
    }
}


void Visualizer::drawTrajectory(cv::Mat& canvas, const cv::Rect& roi) {
    if (history_.size() < 2) return;
    
    // Find displacement range
    float min_x = 0, max_x = 0, min_y = 0, max_y = 0;
    for (const auto& s : history_) {
        min_x = std::min(min_x, s.displacement_x);
        max_x = std::max(max_x, s.displacement_x);
        min_y = std::min(min_y, s.displacement_y);
        max_y = std::max(max_y, s.displacement_y);
    }
    
    float range_x = std::max(max_x - min_x, 1.0f);
    float range_y = std::max(max_y - min_y, 1.0f);
    float range = std::max(range_x, range_y);
    
    // Draw trajectory
    cv::Point last_pt;
    bool has_last = false;
    
    for (const auto& s : history_) {
        int px = roi.x + roi.width/2 + static_cast<int>((s.displacement_x / scale_um_per_px_) / range * roi.width * 0.4);
        int py = roi.y + roi.height/2 - static_cast<int>((s.displacement_y / scale_um_per_px_) / range * roi.height * 0.4);
        
        // Boundary check
        px = std::max(roi.x, std::min(px, roi.x + roi.width));
        py = std::max(roi.y, std::min(py, roi.y + roi.height));
        
        if (has_last) {
            cv::line(canvas, last_pt, cv::Point(px, py), cv::Scalar(0, 255, 0), 1);
        }
        
        last_pt = cv::Point(px, py);
        has_last = true;
    }
    
    // Mark start and end points
    if (!history_.empty()) {
        const auto& first = history_.front();
        int fx = roi.x + roi.width/2 + static_cast<int>((first.displacement_x / scale_um_per_px_) / range * roi.width * 0.4);
        int fy = roi.y + roi.height/2 - static_cast<int>((first.displacement_y / scale_um_per_px_) / range * roi.height * 0.4);
        cv::circle(canvas, cv::Point(fx, fy), 3, cv::Scalar(0, 255, 0), -1);  // Start: green
        
        const auto& last = history_.back();
        int lx = roi.x + roi.width/2 + static_cast<int>((last.displacement_x / scale_um_per_px_) / range * roi.width * 0.4);
        int ly = roi.y + roi.height/2 - static_cast<int>((last.displacement_y / scale_um_per_px_) / range * roi.height * 0.4);
        cv::circle(canvas, cv::Point(lx, ly), 3, cv::Scalar(0, 0, 255), -1);  // End: red
    }
}

void Visualizer::saveFrames(const std::string& prefix) {
    cv::imwrite(prefix + "_raw.png", raw_canvas_);
    cv::imwrite(prefix + "_iwe.png", iwe_display_);
    
    // 数据窗口
    cv::Mat data_canvas(400, 900, CV_8UC3);
    renderDataAnalysis();
    // 注意：这里需要重新获取窗口内容
}

void Visualizer::clearHistory() {
    history_.clear();
    raw_canvas_ = cv::Mat::zeros(H_, W_, CV_8UC3);
}

void Visualizer::setScaleFactor(float scale_um_per_px) {
    scale_um_per_px_ = scale_um_per_px;
}

void Visualizer::setSpeedRange(float min_speed, float max_speed) {
    speed_min_ = min_speed;
    speed_max_ = max_speed;
}

} // namespace viz
