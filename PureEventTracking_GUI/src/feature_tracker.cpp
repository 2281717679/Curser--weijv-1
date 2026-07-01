#include "feature_tracker.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/video/tracking.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace evt {

namespace {

cv::Point2f trimmedMeanFlow(std::vector<cv::Point2f> flows, float keep_ratio = 0.7f) {
    const size_t n = flows.size();
    if (n == 0) return {0.0f, 0.0f};
    if (n < 5) {
        cv::Point2f s(0.0f, 0.0f);
        for (const auto& f : flows) s += f;
        return s * (1.0f / static_cast<float>(n));
    }

    std::vector<float> xs(n), ys(n);
    for (size_t i = 0; i < n; ++i) { xs[i] = flows[i].x; ys[i] = flows[i].y; }
    std::nth_element(xs.begin(), xs.begin() + n / 2, xs.end());
    std::nth_element(ys.begin(), ys.begin() + n / 2, ys.end());
    const float mx = xs[n / 2];
    const float my = ys[n / 2];

    std::sort(flows.begin(), flows.end(), [&](const cv::Point2f& a, const cv::Point2f& b) {
        const float da = (a.x - mx) * (a.x - mx) + (a.y - my) * (a.y - my);
        const float db = (b.x - mx) * (b.x - mx) + (b.y - my) * (b.y - my);
        return da < db;
    });

    const size_t keep = std::max<size_t>(1, static_cast<size_t>(keep_ratio * n));
    cv::Point2f s(0.0f, 0.0f);
    for (size_t i = 0; i < keep; ++i) s += flows[i];
    return s * (1.0f / static_cast<float>(keep));
}

} // namespace

FeatureTracker::FeatureTracker(int width, int height)
    : W_(width), H_(height) {}

void FeatureTracker::setParams(const pet::TrackerParams& p) {
    params_ = p;
}

void FeatureTracker::reset() {
    initialized_ = false;
    prev_.release();
    pts_.clear();
}

void FeatureTracker::detect(const cv::Mat& frame) {
    std::vector<cv::Point2f> corners;
    cv::goodFeaturesToTrack(frame, corners, params_.max_corners, params_.quality_level,
                            params_.min_distance, cv::noArray(), 7, true, 0.04);
    if (!corners.empty()) {
        const cv::TermCriteria crit(cv::TermCriteria::EPS + cv::TermCriteria::MAX_ITER,
                                    30, 0.001);
        cv::cornerSubPix(frame, corners, cv::Size(5, 5), cv::Size(-1, -1), crit);
    }
    pts_ = std::move(corners);
}

TrackResult FeatureTracker::update(const cv::Mat& frame_8u) {
    TrackResult res;
    if (frame_8u.empty()) return res;

    if (!initialized_ || static_cast<int>(pts_.size()) < params_.min_features) {
        detect(frame_8u);
        frame_8u.copyTo(prev_);
        initialized_ = static_cast<int>(pts_.size()) >= params_.min_features;
        res.n_features = static_cast<int>(pts_.size());
        res.valid = false;
        return res;
    }

    std::vector<cv::Point2f> next;
    std::vector<uchar> status;
    std::vector<float> err;
    const cv::TermCriteria crit(cv::TermCriteria::EPS + cv::TermCriteria::COUNT, 30, 0.01);
    const int win = params_.lk_window;
    cv::calcOpticalFlowPyrLK(prev_, frame_8u, pts_, next, status, err,
                             cv::Size(win, win), 6, crit, 0, 1e-3);

    std::vector<cv::Point2f> good_next;
    std::vector<cv::Point2f> flows;
    good_next.reserve(next.size());
    flows.reserve(next.size());
    int good = 0;
    for (size_t i = 0; i < next.size(); ++i) {
        if (!status[i]) continue;
        const cv::Point2f& p = next[i];
        if (p.x < 0 || p.y < 0 || p.x >= W_ || p.y >= H_) continue;
        flows.emplace_back(next[i].x - pts_[i].x, next[i].y - pts_[i].y);
        good_next.push_back(p);
        ++good;
    }

    if (good >= params_.min_features) {
        const cv::Point2f mflow = trimmedMeanFlow(flows);
        res.valid = true;
        res.dx_px = mflow.x;
        res.dy_px = mflow.y;
        pts_ = std::move(good_next);
        frame_8u.copyTo(prev_);
        if (static_cast<int>(pts_.size()) < params_.redetect_features) {
            detect(frame_8u);
        }
    } else {
        detect(frame_8u);
        frame_8u.copyTo(prev_);
        res.valid = false;
    }
    res.n_features = static_cast<int>(pts_.size());
    return res;
}

} // namespace evt
