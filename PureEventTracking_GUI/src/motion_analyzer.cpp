#include "motion_analyzer.h"
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>

namespace evt {

MotionAnalyzer::MotionAnalyzer(int img_w, int img_h)
    : W_(img_w), H_(img_h), tracker_(img_w, img_h),
      ts_img_(img_h, img_w, CV_64F, cv::Scalar(0.0)) {}

void MotionAnalyzer::setTimeSurfaceParams(const pet::TimeSurfaceParams& p) {
    ts_params_ = p;
    if (ts_params_.gaussian_blur_ksize % 2 == 0) {
        ts_params_.gaussian_blur_ksize += 1;
    }
}

void MotionAnalyzer::setTrackerParams(const pet::TrackerParams& p) {
    tracker_.setParams(p);
    tracker_.reset();
}

void MotionAnalyzer::setAnalysisParams(const pet::AnalysisParams& p) {
    analysis_params_ = p;
}

float MotionAnalyzer::applyDeadband(float v, float deadband) {
    return (std::fabs(v) < deadband) ? 0.0f : v;
}

void MotionAnalyzer::addEvents(const dvs::Event* events, size_t count) {
    if (count == 0) return;
    std::lock_guard<std::mutex> lock(accum_mutex_);
    for (size_t i = 0; i < count; ++i) {
        const dvs::Event& e = events[i];
        if (e.x < W_ && e.y < H_) {
            ts_img_.at<double>(e.y, e.x) = static_cast<double>(e.timestamp);
        }
        if (e.timestamp > last_event_ts_) last_event_ts_ = e.timestamp;
    }
    pending_events_ += count;
    total_events_ += count;
}

void MotionAnalyzer::buildTimeSurface(const cv::Mat& ts_copy, uint64_t now_ts,
                                      cv::Mat& frame_out) const {
    cv::Mat dt;
    cv::subtract(static_cast<double>(now_ts), ts_copy, dt);
    cv::Mat decay;
    cv::exp(dt * (-1.0 / ts_params_.timesurface_tau_us), decay);
    decay.convertTo(frame_out, CV_8U, 255.0);
    const int k = std::max(1, ts_params_.gaussian_blur_ksize | 1);
    cv::GaussianBlur(frame_out, frame_out, cv::Size(k, k), 0.0);
}

bool MotionAnalyzer::processFrame() {
    cv::Mat ts_copy;
    uint64_t now_ts = 0;
    int win_events = 0;
    {
        std::lock_guard<std::mutex> lock(accum_mutex_);
        if (last_event_ts_ == 0) return false;
        if (last_event_ts_ <= last_built_ts_) return false;
        ts_img_.copyTo(ts_copy);
        now_ts = last_event_ts_;
        win_events = static_cast<int>(pending_events_);
        pending_events_ = 0;
    }
    last_built_ts_ = now_ts;

    cv::Mat frame;
    buildTimeSurface(ts_copy, now_ts, frame);

    const TrackResult tr = tracker_.update(frame);
    last_n_features_ = tr.n_features;
    last_window_events_ = win_events;

    if (!first_ts_) {
        first_ts_ = now_ts;
        last_proc_ts_ = now_ts;
    }

    cv::Mat dbg;
    cv::cvtColor(frame, dbg, cv::COLOR_GRAY2BGR);
    for (const auto& p : tracker_.points()) {
        cv::circle(dbg, p, 3, cv::Scalar(0, 255, 0), -1, cv::LINE_AA);
    }

    if (!tracker_.initialized()) {
        std::lock_guard<std::mutex> lock(hist_mutex_);
        debug_frame_ = dbg;
        return false;
    }

    if (!tracking_started_) {
        tracking_started_ = true;
        last_proc_ts_ = now_ts;
    }

    const double dt_s = (now_ts > last_proc_ts_)
                            ? static_cast<double>(now_ts - last_proc_ts_) * 1e-6
                            : 0.0;
    last_proc_ts_ = now_ts;

    last_frame_disp_px_ = tr.valid ? std::hypot(tr.dx_px, tr.dy_px) : 0.0f;
    const bool jump_artifact =
        (tr.valid && last_frame_disp_px_ > analysis_params_.max_frame_step_px);

    const float scale = analysis_params_.scale_um_per_px;
    float vx_um = 0.0f, vy_um = 0.0f;
    if (tr.valid && !jump_artifact) {
        const float idx = applyDeadband(tr.dx_px, analysis_params_.frame_disp_deadband_px);
        const float idy = applyDeadband(tr.dy_px, analysis_params_.frame_disp_deadband_px);
        pos_px_x_ += idx;
        pos_px_y_ += idy;
        if (dt_s > 1e-6) {
            vx_um = static_cast<float>(idx * scale / dt_s);
            vy_um = static_cast<float>(-idy * scale / dt_s);
        }
    }

    overspeed_ = last_frame_disp_px_ > analysis_params_.overspeed_warn_px;

    const float event_rate_per_ms = (dt_s > 1e-6) ?
        static_cast<float>(win_events / (dt_s * 1000.0)) : 0.0f;

    const bool low_event_rate = event_rate_per_ms < analysis_params_.zupt_event_rate;
    const bool low_speed = std::abs(vx_um) < analysis_params_.zupt_speed &&
                           std::abs(vy_um) < analysis_params_.zupt_speed;
    const bool few_features = last_n_features_ < analysis_params_.zupt_features;

    if (low_event_rate && low_speed && few_features) {
        zupt_consecutive_static_frames_++;
    } else {
        zupt_consecutive_static_frames_ = 0;
        zupt_is_static_ = false;
    }

    if (zupt_consecutive_static_frames_ >= analysis_params_.zupt_consecutive) {
        zupt_is_static_ = true;
        vx_buf_.clear();
        vy_buf_.clear();
        vx_um = vy_um = 0.0f;
    }

    vx_buf_.push_back(vx_um);
    vy_buf_.push_back(vy_um);
    if (static_cast<int>(vx_buf_.size()) > analysis_params_.smooth_window) {
        vx_buf_.pop_front();
        vy_buf_.pop_front();
    }
    float svx = 0.0f, svy = 0.0f;
    for (float v : vx_buf_) svx += v;
    for (float v : vy_buf_) svy += v;
    svx /= static_cast<float>(vx_buf_.size());
    svy /= static_cast<float>(vy_buf_.size());
    svx = applyDeadband(svx, analysis_params_.speed_deadband_um_s);
    svy = applyDeadband(svy, analysis_params_.speed_deadband_um_s);

    MotionSample s;
    s.timestamp_us = now_ts;
    s.x_um = static_cast<float>(pos_px_x_ * scale);
    s.y_um = static_cast<float>(-pos_px_y_ * scale);
    s.vx_um_s = svx;
    s.vy_um_s = svy;
    s.speed_um_s = std::sqrt(svx * svx + svy * svy);
    s.n_features = tr.n_features;
    s.event_rate = (dt_s > 1e-6) ? static_cast<int>(win_events / (dt_s * 1000.0)) : 0;

    {
        std::lock_guard<std::mutex> lock(hist_mutex_);
        history_.push_back(s);
        debug_frame_ = dbg;
        current_event_rate_ = s.event_rate;
    }
    version_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

std::vector<MotionSample> MotionAnalyzer::snapshot() const {
    std::lock_guard<std::mutex> lock(hist_mutex_);
    return history_;
}

AnalyzerStatus MotionAnalyzer::status() const {
    AnalyzerStatus st;
    {
        std::lock_guard<std::mutex> lock(accum_mutex_);
        st.total_events = total_events_;
    }
    st.event_rate = current_event_rate_;
    st.n_features = last_n_features_;
    st.tracking = tracking_started_;
    st.frame_disp_px = last_frame_disp_px_;
    st.overspeed = overspeed_;
    st.zupt_active = zupt_is_static_;
    {
        std::lock_guard<std::mutex> lock(hist_mutex_);
        st.sample_count = static_cast<int>(history_.size());
    }
    return st;
}

bool MotionAnalyzer::getDebugFrame(cv::Mat& out) const {
    std::lock_guard<std::mutex> lock(hist_mutex_);
    if (debug_frame_.empty()) return false;
    debug_frame_.copyTo(out);
    return true;
}

bool MotionAnalyzer::saveCSV(const std::string& filepath) const {
    std::lock_guard<std::mutex> lock(hist_mutex_);
    std::ofstream f(filepath);
    if (!f.is_open()) return false;

    f << "timestamp_us,time_s,x_um,y_um,vx_um_s,vy_um_s,speed_um_s,n_features,event_rate\n";
    f << std::fixed << std::setprecision(4);
    for (const auto& s : history_) {
        const double t_s = (s.timestamp_us - first_ts_) * 1e-6;
        f << s.timestamp_us << ',' << t_s << ','
          << s.x_um << ',' << s.y_um << ','
          << s.vx_um_s << ',' << s.vy_um_s << ','
          << s.speed_um_s << ',' << s.n_features << ',' << s.event_rate << '\n';
    }
    return true;
}

} // namespace evt
