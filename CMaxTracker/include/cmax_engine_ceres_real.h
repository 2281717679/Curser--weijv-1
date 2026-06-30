#pragma once

// Real Ceres-based Contrast Maximization Engine
// Requires: Ceres Solver library to be installed

#ifdef USE_REAL_CERES

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <ceres/ceres.h>
#include <vector>

namespace cmax {

/**
 * Cost function for Contrast Maximization
 * Uses Ceres auto-differentiation for gradient computation
 */
class ContrastCostFunction : public ceres::SizedCostFunction<1, 2> {
public:
    ContrastCostFunction(const std::vector<dvs::Event>& events,
                         int img_width, int img_height);

    virtual bool Evaluate(double const* const* parameters,
                          double* residuals,
                          double** jacobians) const override;

private:
    const std::vector<dvs::Event>& events_;
    int W_, H_;

    // Generate IWE and compute variance
    double computeVariance(double vx, double vy) const;
};

/**
 * Real Ceres-based CMax Engine
 */
class CMaxEngineCeresReal {
public:
    CMaxEngineCeresReal(int img_width, int img_height,
                        float vx_min = -200.0f, float vx_max = 200.0f,
                        float vy_min = -50.0f, float vy_max = 50.0f);

    ~CMaxEngineCeresReal();

    dvs::MotionEstimate estimate(const std::vector<dvs::Event>& events);

    void getLastIWE(cv::Mat& out) const;
    void getLastIWEColor(cv::Mat& out, int colormap = cv::COLORMAP_JET) const;

    void setSearchRange(float vx_min, float vx_max,
                        float vy_min, float vy_max);
    void reset();

private:
    int W_, H_;
    float vx_min_, vx_max_, vy_min_, vy_max_;
    float variance_threshold_;

    cv::Mat last_iwe_;
    float last_vx_, last_vy_;
    bool has_last_estimate_;

    // Ceres problem setup
    void setupProblem(const std::vector<dvs::Event>& events,
                      double* velocity);

    float generateIWE(const std::vector<dvs::Event>& events,
                      float vx, float vy, cv::Mat& iwe) const;
};

} // namespace cmax

#endif // USE_REAL_CERES
