#pragma once
#include "motion_analyzer.h"
#include <opencv2/core.hpp>
#include <vector>
#include <string>

namespace evt {

// Analysis results structure:
// Always calculate BOTH stable and start-stop parameters if corresponding data exists
// Stable: from all low-speed data (< 30 um/s peaks)
// Start-Stop: from high-speed peaks (>= 30 um/s)
struct AnalysisResults {
    // Flags indicating presence of each type of motion
    bool has_stable_motion = false;      // true if any peaks < 30 um/s exist
    bool has_start_stop_motion = false;  // true if any peaks >= 30 um/s exist
    float max_global_speed = 0.0f;       // global maximum speed for reference
    
    // ========== Global Statistics (from all data) ==========
    float x_max_um = 0.0f;               // global max/min (all data)
    float x_min_um = 0.0f;
    float y_max_um = 0.0f;
    float y_min_um = 0.0f;
    float total_disp_max_um = 0.0f;
    float total_disp_min_um = 0.0f;
    
    // ========== Low-Speed Statistics (speed < 10 um/s) ==========
    // Displacement range during low-speed motion only
    float low_speed_x_max_um = 0.0f;
    float low_speed_x_min_um = 0.0f;
    float low_speed_y_max_um = 0.0f;
    float low_speed_y_min_um = 0.0f;
    float low_speed_total_disp_max_um = 0.0f;
    float low_speed_total_disp_min_um = 0.0f;
    // Speed range during low-speed motion only
    float low_speed_vx_max = 0.0f;
    float low_speed_vx_min = 0.0f;
    float low_speed_vy_max = 0.0f;
    float low_speed_vy_min = 0.0f;
    float low_speed_max = 0.0f;
    float low_speed_min = 0.0f;
    
    // ========== High-Speed Statistics (speed >= 10 um/s) ==========
    // Displacement range during high-speed motion only
    float high_speed_x_max_um = 0.0f;
    float high_speed_x_min_um = 0.0f;
    float high_speed_y_max_um = 0.0f;
    float high_speed_y_min_um = 0.0f;
    float high_speed_total_disp_max_um = 0.0f;
    float high_speed_total_disp_min_um = 0.0f;
    
    // Frequency analysis (from low-speed peaks < 30 um/s only)
    float min_frequency_hz = 0.0f;
    float max_frequency_hz = 0.0f;
    float dominant_frequency_hz = 0.0f;
    int low_speed_peak_count = 0;        // count of < 30 um/s peaks
    
    // Velocity stability metrics (from all data)
    float vx_std = 0.0f;
    float vy_std = 0.0f;
    float speed_std = 0.0f;
    
    // ========== Start-Stop Motion Mode (v >= 30 um/s peaks) ==========
    int peak_count = 0;                    // Number of high-speed peaks
    float max_speed = 0.0f;               // Maximum speed recorded (from high peaks)
    
    // Per-peak integrated displacements (average across all high-speed peaks)
    float avg_peak_x_displacement_um = 0.0f;
    float avg_peak_total_displacement_um = 0.0f;
    
    // vy peak direction analysis: positive vy = rising motion, negative vy = falling motion
    int rise_peak_count = 0;              // Number of peaks with positive vy (rising)
    int fall_peak_count = 0;              // Number of peaks with negative vy (falling)
    float avg_rise_time_ms = 0.0f;        // Average 10%-90% rise time (for rising peaks)
    float avg_fall_time_ms = 0.0f;        // Average 10%-90% fall time (for falling peaks)
    float avg_rise_y_displacement_um = 0.0f;  // Average Y displacement for rising peaks (vy > 0)
    float avg_fall_y_displacement_um = 0.0f;  // Average Y displacement for falling peaks (vy < 0)
    
    // Acceleration metrics from high-speed motion (from numerical differentiation)
    float max_ax = 0.0f;                  // um/s^2
    float min_ax = 0.0f;
    float max_ay = 0.0f;
    float min_ay = 0.0f;
    
    // ========== Common Parameters (always calculated) ==========
    float equiv_stiffness_n_m = 0.0f;     // N/m
    float equiv_damping_ratio = 0.0f;     // Dimensionless
    
    // ========== Global Velocity Extremes (from all data) ==========
    float vx_max = 0.0f;                  // Maximum vx (um/s)
    float vx_min = 0.0f;                  // Minimum vx (um/s)
    float vy_max = 0.0f;                  // Maximum vy (um/s)
    float vy_min = 0.0f;                  // Minimum vy (um/s)
    
    // ========== Y Direction Displacement Extremes per Peak ==========
    float y_up_disp_max_um = 0.0f;        // Maximum Y displacement for upward (rising) peaks
    float y_up_disp_min_um = 0.0f;        // Minimum Y displacement for upward (rising) peaks
    float y_down_disp_max_um = 0.0f;      // Maximum Y displacement for downward (falling) peaks  
    float y_down_disp_min_um = 0.0f;      // Minimum Y displacement for downward (falling) peaks
};

// Run post-analysis and display interactive window
// Returns true if user chose to save as PDF
bool runPostAnalysis(const std::vector<MotionSample>& samples,
                     float scale_um_per_px,
                     const std::string& out_dir);

// Save analysis results and plots to PDF
void saveAnalysisToPDF(const std::vector<MotionSample>& samples,
                       const AnalysisResults& results,
                       const std::string& filepath);

// Calculate all analysis metrics
AnalysisResults calculateMetrics(const std::vector<MotionSample>& samples,
                                  float scale_um_per_px);

// Calculate required canvas height for the report
int calculateCanvasHeight(const std::vector<MotionSample>& samples,
                          const AnalysisResults& res);

// Draw analysis window
void drawAnalysisWindow(cv::Mat& canvas,
                        const std::vector<MotionSample>& samples,
                        const AnalysisResults& results);

} // namespace evt
