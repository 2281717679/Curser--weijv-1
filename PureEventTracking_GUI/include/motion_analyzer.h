#pragma once
#include "app_params.h"
#include "sdk_wrapper.h"
#include "feature_tracker.h"
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include <opencv2/core.hpp>

namespace evt {

struct MotionSample {
    uint64_t timestamp_us = 0;
    float x_um = 0.0f;
    float y_um = 0.0f;
    float vx_um_s = 0.0f;
    float vy_um_s = 0.0f;
    float speed_um_s = 0.0f;
    int n_features = 0;
    int event_rate = 0;
};

struct AnalyzerStatus {
    uint64_t total_events = 0;
    int event_rate = 0;
    int n_features = 0;
    int sample_count = 0;
    bool tracking = false;
    float frame_disp_px = 0.0f;
    bool overspeed = false;
    bool zupt_active = false;
};

class MotionAnalyzer {
public:
    MotionAnalyzer(int img_w, int img_h);

    void setTimeSurfaceParams(const pet::TimeSurfaceParams& p);
    void setTrackerParams(const pet::TrackerParams& p);
    void setAnalysisParams(const pet::AnalysisParams& p);

    void addEvents(const dvs::Event* events, size_t count);
    bool processFrame();

    std::vector<MotionSample> snapshot() const;
    AnalyzerStatus status() const;
    bool getDebugFrame(cv::Mat& out) const;
    uint64_t version() const { return version_.load(std::memory_order_relaxed); }
    uint64_t firstTimestamp() const { return first_ts_; }

    bool saveCSV(const std::string& filepath) const;

private:
    int W_, H_;
    pet::TimeSurfaceParams ts_params_;
    pet::AnalysisParams analysis_params_;
    FeatureTracker tracker_;

    mutable std::mutex accum_mutex_;
    cv::Mat ts_img_;
    uint64_t last_event_ts_ = 0;
    uint64_t pending_events_ = 0;
    uint64_t total_events_ = 0;

    bool tracking_started_ = false;
    uint64_t first_ts_ = 0;
    uint64_t last_proc_ts_ = 0;
    uint64_t last_built_ts_ = 0;
    double pos_px_x_ = 0.0, pos_px_y_ = 0.0;
    int last_window_events_ = 0;
    int current_event_rate_ = 0;
    int last_n_features_ = 0;
    float last_frame_disp_px_ = 0.0f;
    bool overspeed_ = false;
    int zupt_consecutive_static_frames_ = 0;
    bool zupt_is_static_ = false;

    std::deque<float> vx_buf_, vy_buf_;

    mutable std::mutex hist_mutex_;
    std::vector<MotionSample> history_;
    cv::Mat debug_frame_;
    std::atomic<uint64_t> version_{0};

    static float applyDeadband(float v, float deadband);
    void buildTimeSurface(const cv::Mat& ts_copy, uint64_t now_ts, cv::Mat& frame_out) const;
};

} // namespace evt
