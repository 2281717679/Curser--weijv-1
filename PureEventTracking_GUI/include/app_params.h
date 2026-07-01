#pragma once
#include <string>

namespace pet {

struct CameraParams {
    int bias_diff_on = 35;
    int bias_diff_off = 35;
    int bias_hpf = 40;
    int bias_refr = 20;
    int roi_x = 320;
    int roi_y = 180;
    int roi_w = 640;
    int roi_h = 360;
    bool etf_enable = true;
    int etf_threshold_ms = 5;
    std::string output_dir = "./results";
};

struct TimeSurfaceParams {
    double timesurface_tau_us = 20000.0;
    int process_interval_ms = 3;
    int gaussian_blur_ksize = 3;
};

struct TrackerParams {
    int max_corners = 40;
    int lk_window = 71;
    int min_features = 6;
    int redetect_features = 12;
    float quality_level = 0.05f;
    float min_distance = 8.0f;
};

struct AnalysisParams {
    float scale_um_per_px = 0.86f;
    int smooth_window = 5;
    float overspeed_warn_px = 40.0f;
    float frame_disp_deadband_px = 0.15f;
    float max_frame_step_px = 50.0f;
    float speed_deadband_um_s = 4.0f;
    float zupt_event_rate = 3.0f;
    float zupt_speed = 3.0f;
    int zupt_features = 8;
    int zupt_consecutive = 3;
};

struct DisplayParams {
    bool params_sidebar_visible = true;
    float params_sidebar_width_px = 320.0f;
    float image_panel_ratio = 0.42f;
    int chart_refresh_ms = 33;
    // 图表时间轴：false=全程，true=仅显示最近 time_window_sec 秒
    bool chart_use_time_window = false;
    float chart_time_window_sec = 5.0f;
};

struct AppParams {
    CameraParams camera;
    TimeSurfaceParams time_surface;
    TrackerParams tracker;
    AnalysisParams analysis;
    DisplayParams display;
};

} // namespace pet
