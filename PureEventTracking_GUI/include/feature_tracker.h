#pragma once
#include "app_params.h"
#include <opencv2/core.hpp>
#include <vector>

namespace evt {

struct TrackResult {
    bool valid = false;
    float dx_px = 0.0f;
    float dy_px = 0.0f;
    int n_features = 0;
};

class FeatureTracker {
public:
    FeatureTracker(int width, int height);

    void setParams(const pet::TrackerParams& p);
    pet::TrackerParams params() const { return params_; }

    void reset();
    TrackResult update(const cv::Mat& frame_8u);

    const std::vector<cv::Point2f>& points() const { return pts_; }
    bool initialized() const { return initialized_; }

private:
    int W_, H_;
    pet::TrackerParams params_;
    bool initialized_ = false;
    cv::Mat prev_;
    std::vector<cv::Point2f> pts_;

    void detect(const cv::Mat& frame);
};

} // namespace evt
