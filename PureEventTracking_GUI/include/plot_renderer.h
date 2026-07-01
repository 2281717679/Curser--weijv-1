#pragma once
#include "motion_analyzer.h"
#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace viz {

struct ChartViewConfig {
    bool use_time_window = false;
    float time_window_sec = 5.0f;
};

class PlotRenderer {
public:
    explicit PlotRenderer(std::string output_prefix);

    void drawTrajectory(cv::Mat& img, const std::vector<evt::MotionSample>& samples,
                        const evt::AnalyzerStatus& status,
                        const ChartViewConfig& view) const;
    void drawSpeedVsTime(cv::Mat& img, const std::vector<evt::MotionSample>& samples,
                         const ChartViewConfig& view) const;
    void drawVxVsTime(cv::Mat& img, const std::vector<evt::MotionSample>& samples,
                      const ChartViewConfig& view) const;
    void drawVyVsTime(cv::Mat& img, const std::vector<evt::MotionSample>& samples,
                      const ChartViewConfig& view) const;

    void saveFinalPlots() const;

private:
    std::string prefix_;
    mutable cv::Mat traj_canvas_;
    mutable cv::Mat speed_canvas_;
    mutable cv::Mat vx_canvas_;
    mutable cv::Mat vy_canvas_;
};

} // namespace viz
