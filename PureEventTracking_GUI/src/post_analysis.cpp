#include "post_analysis.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <fstream>
#include <vector>
#include <ctime>

// Windows API for file dialog
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#pragma comment(lib, "comdlg32.lib")
#endif

namespace evt {

namespace {
    // Smooth scrolling state - using floating-point for continuous motion
    double g_scroll_position = 0.0;      // Primary scroll position (float for smoothness)
    int g_scroll_offset = 0;             // Integer version for rendering
    
    // Save button region for mouse interaction
    struct ButtonRegion {
        int x, y, w, h;
        bool visible;
    };
    ButtonRegion g_save_button = {0, 0, 120, 35, false};
    bool g_save_pending = false;
    
    // Report canvas / viewport (viewport adapts to screen at runtime)
    const int g_window_width = 1200;
    int g_view_height = 900;
    int g_display_width = 1200;
    int g_display_height = 900;
    int g_canvas_height = 3200;

    constexpr int kScrollbarW = 18;
    constexpr int kScrollbarPad = 4;
    
    // Clear layout constants with generous spacing
    const int MARGIN_LEFT = 50;
    const int MARGIN_RIGHT = 50;

    int contentWidth() { return g_window_width - MARGIN_LEFT - MARGIN_RIGHT; }
    const int SECTION_SPACING = 45;
    const int SUBSECTION_SPACING = 25;
    
    // High-contrast academic color scheme for maximum clarity
    const cv::Scalar COLOR_BG(255, 255, 255);           // Pure white background
    const cv::Scalar COLOR_TEXT_PRIMARY(0, 0, 0);       // Pure black for main text
    const cv::Scalar COLOR_TEXT_SECONDARY(60, 60, 60); // Dark gray for secondary
    const cv::Scalar COLOR_ACCENT(0, 51, 102);        // Deep blue accent
    const cv::Scalar COLOR_HEADER_BG(240, 240, 245);    // Light blue-gray header
    const cv::Scalar COLOR_BORDER(180, 180, 190);     // Clear border
    const cv::Scalar COLOR_GRID(220, 220, 225);        // Light grid
    
    // High-contrast data visualization colors (BGR format for OpenCV)
    const cv::Scalar COLOR_DATA_1(34, 34, 178);      // Firebrick red
    const cv::Scalar COLOR_DATA_2(0, 100, 0);        // Dark green
    const cv::Scalar COLOR_DATA_3(255, 150, 50);     // Light blue
    const cv::Scalar COLOR_DATA_4(255, 140, 0);      // Dark orange
    const cv::Scalar COLOR_DATA_5(128, 0, 128);      // Purple
    
    // Trajectory plot constants - larger for clarity
    constexpr int kTrajW = 560;
    constexpr int kTrajH = 560;
    const int kTrajLeft = 65, kTrajRight = 35, kTrajTop = 55, kTrajBottom = 45;
    
    constexpr int kFont = cv::FONT_HERSHEY_SIMPLEX;
    constexpr int kFontBold = cv::FONT_HERSHEY_DUPLEX;
    
    // Helper: format number with proper precision
    std::string fmt(double v, int prec = 2) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(prec) << v;
        return oss.str();
    }
    
    std::string fmtInt(int v) {
        return std::to_string(v);
    }

    // Nice tick step calculation
    double niceStep(double range, int target) {
        if (range <= 0) return 1.0;
        const double raw = range / std::max(1, target);
        const double mag = std::pow(10.0, std::floor(std::log10(raw)));
        const double norm = raw / mag;
        double nice;
        if (norm < 1.5) nice = 1.0;
        else if (norm < 3.0) nice = 2.0;
        else if (norm < 7.0) nice = 5.0;
        else nice = 10.0;
        return nice * mag;
    }

    int precForStep(double step) {
        if (step >= 1.0) return 0;
        if (step >= 0.1) return 1;
        return 2;
    }

    void putVerticalText(cv::Mat& img, const std::string& text, cv::Point topLeft,
                         double scale, const cv::Scalar& color) {
        int base = 0;
        const cv::Size sz = cv::getTextSize(text, kFont, scale, 1, &base);
        cv::Mat strip(sz.height + base + 4, sz.width + 4, CV_8UC3, COLOR_BG);
        cv::putText(strip, text, {2, sz.height + 2}, kFont, scale, color, 1, cv::LINE_AA);
        cv::Mat rot;
        cv::rotate(strip, rot, cv::ROTATE_90_COUNTERCLOCKWISE);
        cv::Rect roi(topLeft.x, topLeft.y, rot.cols, rot.rows);
        if (roi.x >= 0 && roi.y >= 0 && roi.x + roi.width <= img.cols &&
            roi.y + roi.height <= img.rows) {
            rot.copyTo(img(roi));
        }
    }

    void centeredText(cv::Mat& img, const std::string& text, int cx, int y,
                      double scale, const cv::Scalar& color, int thickness = 1) {
        int base = 0;
        const cv::Size sz = cv::getTextSize(text, kFont, scale, thickness, &base);
        cv::putText(img, text, {cx - sz.width / 2, y}, kFont, scale, color, thickness, cv::LINE_AA);
    }
    
    void rightAlignedText(cv::Mat& img, const std::string& text, int rx, int y,
                         double scale, const cv::Scalar& color, int thickness = 1) {
        int base = 0;
        const cv::Size sz = cv::getTextSize(text, kFont, scale, thickness, &base);
        cv::putText(img, text, {rx - sz.width, y}, kFont, scale, color, thickness, cv::LINE_AA);
    }

    // OpenCV Hershey fonts cannot render Unicode superscript; draw "2" manually.
    void putTextUmPerSec2(cv::Mat& img, const std::string& prefix, cv::Point org,
                          double scale, const cv::Scalar& color, int thickness = 1) {
        cv::putText(img, prefix, org, kFont, scale, color, thickness, cv::LINE_AA);
        int baseline = 0;
        const cv::Size base_sz = cv::getTextSize(prefix, kFont, scale, thickness, &baseline);
        const double super_scale = scale * 0.68;
        const int super_th = std::max(1, thickness);
        const int super_x = org.x + base_sz.width;
        const int super_y = org.y - static_cast<int>(scale * 9);
        cv::putText(img, "2", {super_x, super_y}, kFont, super_scale, color, super_th, cv::LINE_AA);
        int super_base = 0;
        const cv::Size super_sz = cv::getTextSize("2", kFont, super_scale, super_th, &super_base);
        cv::putText(img, ")", {super_x + super_sz.width, org.y}, kFont, scale, color, thickness,
                    cv::LINE_AA);
    }

    void putYAxisLabel(cv::Mat& img, const std::string& ylabel, cv::Point org,
                       double scale, const cv::Scalar& color) {
        constexpr const char* kSqSuffix = "(um/s^2)";
        constexpr size_t kSqSuffixLen = 8;
        if (ylabel.size() > kSqSuffixLen &&
            ylabel.compare(ylabel.size() - kSqSuffixLen, kSqSuffixLen, kSqSuffix) == 0) {
            const std::string prefix = ylabel.substr(0, ylabel.size() - kSqSuffixLen) + "(um/s";
            putTextUmPerSec2(img, prefix, org, scale, color);
        } else {
            cv::putText(img, ylabel, org, kFont, scale, color, 1, cv::LINE_AA);
        }
    }

    void putUnitText(cv::Mat& img, const std::string& unit, cv::Point org,
                     double scale, const cv::Scalar& color) {
        if (unit == "um/s^2") {
            cv::putText(img, "um/s", org, kFont, scale, color, 1, cv::LINE_AA);
            int baseline = 0;
            const cv::Size base_sz = cv::getTextSize("um/s", kFont, scale, 1, &baseline);
            const double super_scale = scale * 0.68;
            const int super_x = org.x + base_sz.width;
            const int super_y = org.y - static_cast<int>(scale * 9);
            cv::putText(img, "2", {super_x, super_y}, kFont, super_scale, color, 1, cv::LINE_AA);
        } else {
            cv::putText(img, unit, org, kFont, scale, color, 1, cv::LINE_AA);
        }
    }

    std::string getCurrentTimestamp() {
        time_t now = time(0);
        tm ltm;
        localtime_s(&ltm, &now);
        char buf[80];
        sprintf_s(buf, "%04d-%02d-%02d %02d:%02d:%02d", 
                  1900 + ltm.tm_year, 1 + ltm.tm_mon, ltm.tm_mday,
                  ltm.tm_hour, ltm.tm_min, ltm.tm_sec);
        return std::string(buf);
    }

    float calcStd(const std::vector<float>& data) {
        if (data.size() < 2) return 0.0f;
        float mean = std::accumulate(data.begin(), data.end(), 0.0f) / data.size();
        float sq_sum = 0.0f;
        for (float v : data) {
            sq_sum += (v - mean) * (v - mean);
        }
        return std::sqrt(sq_sum / (data.size() - 1));
    }

    struct Peak {
        int index;
        float value;
        float time_s;
    };

    std::vector<Peak> findPeaks(const std::vector<float>& signal,
                                const std::vector<float>& times,
                                float threshold,
                                bool find_max = true) {
        std::vector<Peak> peaks;
        for (size_t i = 1; i < signal.size() - 1; ++i) {
            // Skip if below threshold
            if (std::abs(signal[i]) <= threshold) continue;
            
            bool is_peak = false;
            if (find_max) {
                // Check for local maximum (strictly greater than neighbors)
                is_peak = (signal[i] > signal[i-1] && signal[i] > signal[i+1]);
                
                // Handle plateau: find center of plateau region
                if (!is_peak && signal[i] > signal[i-1] && signal[i] == signal[i+1]) {
                    // Found start of plateau, find end
                    size_t plateau_start = i;
                    size_t plateau_end = i;
                    while (plateau_end + 1 < signal.size() && 
                           signal[plateau_end] == signal[plateau_end + 1] &&
                           signal[plateau_end] > threshold) {
                        plateau_end++;
                    }
                    // Only count if plateau ends with a decline
                    if (plateau_end + 1 < signal.size() && signal[plateau_end] > signal[plateau_end + 1]) {
                        // Use middle of plateau as peak position
                        size_t center = (plateau_start + plateau_end) / 2;
                        peaks.push_back({static_cast<int>(center), signal[center], times[center]});
                        i = plateau_end; // Skip past plateau
                        continue;
                    }
                }
            } else {
                // Check for local minimum
                is_peak = (signal[i] < signal[i-1] && signal[i] < signal[i+1]);
            }
            
            if (is_peak) {
                peaks.push_back({static_cast<int>(i), signal[i], times[i]});
            }
        }
        return peaks;
    }

    // Merge peaks that are too close in time (within min_time_interval seconds)
    std::vector<Peak> mergeClosePeaks(const std::vector<Peak>& peaks, 
                                      float min_time_interval = 0.5f) {
        if (peaks.size() <= 1) return peaks;
        
        std::vector<Peak> merged;
        merged.push_back(peaks[0]); // Start with first peak
        
        for (size_t i = 1; i < peaks.size(); ++i) {
            const Peak& current = peaks[i];
            Peak& last_merged = merged.back();
            
            // Check if current peak is close to last merged peak
            float time_diff = current.time_s - last_merged.time_s;
            
            if (time_diff < min_time_interval) {
                // Merge: keep the peak with higher value (max speed)
                if (current.value > last_merged.value) {
                    last_merged = current; // Replace with higher peak
                }
                // If same value, keep the earlier one (already there)
            } else {
                // Not close, add as new peak
                merged.push_back(current);
            }
        }
        
        return merged;
    }

    float calcRiseTime(const std::vector<float>& signal,
                       const std::vector<float>& times,
                       int peak_idx,
                       float baseline = 0.0f) {
        if (peak_idx <= 0 || peak_idx >= static_cast<int>(signal.size())) return 0.0f;
        
        float peak_val = signal[peak_idx];
        float amplitude = peak_val - baseline;
        float t10 = baseline + 0.1f * amplitude;
        float t90 = baseline + 0.9f * amplitude;
        
        float t_start = times[peak_idx];
        for (int i = peak_idx; i >= 0; --i) {
            if ((amplitude > 0 && signal[i] <= t10) || (amplitude < 0 && signal[i] >= t10)) {
                t_start = times[i];
                break;
            }
        }
        
        float t_end = times[peak_idx];
        for (int i = peak_idx; i >= 0; --i) {
            if ((amplitude > 0 && signal[i] <= t90) || (amplitude < 0 && signal[i] >= t90)) {
                t_end = times[i];
                break;
            }
        }
        
        return (t_end - t_start) * 1000.0f;
    }

    // ===== Professional Academic Drawing Functions =====
    
    void drawPaperHeader(cv::Mat& img, int& y, float duration_s, int sample_count) {
        // Title - Large and clear
        cv::putText(img, "Event-Based Motion Tracking Analysis",
                   {MARGIN_LEFT, y}, kFontBold, 0.85, COLOR_ACCENT, 2, cv::LINE_AA);
        
        // Save as PDF button (top right)
        int btn_x = g_window_width - MARGIN_RIGHT - 140;
        int btn_y = y - 25;
        int btn_w = 120;
        int btn_h = 32;
        
        // Button background (3D effect)
        cv::rectangle(img, {btn_x + 2, btn_y + 2}, {btn_x + btn_w + 2, btn_y + btn_h + 2}, 
                     cv::Scalar(180, 180, 180), cv::FILLED);  // Shadow
        cv::rectangle(img, {btn_x, btn_y}, {btn_x + btn_w, btn_y + btn_h}, 
                     COLOR_ACCENT, cv::FILLED);  // Button face
        cv::rectangle(img, {btn_x, btn_y}, {btn_x + btn_w, btn_y + btn_h}, 
                     cv::Scalar(0, 51, 102), 2, cv::LINE_AA);  // Border
        
        // Button text
        std::string btn_text = "Save as PDF";
        int text_w = cv::getTextSize(btn_text, kFontBold, 0.45, 1, nullptr).width;
        int text_x = btn_x + (btn_w - text_w) / 2;
        int text_y = btn_y + 22;
        cv::putText(img, btn_text, {text_x, text_y}, kFontBold, 0.45, COLOR_BG, 1, cv::LINE_AA);
        
        // Update button region for mouse interaction
        g_save_button = {btn_x, btn_y, btn_w, btn_h, true};
        
        y += 40;
        
        // System info
        cv::putText(img, "DVS Dynamic Vision Sensor Measurement System",
                   {MARGIN_LEFT, y}, kFont, 0.50, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        y += 28;
        
        // Metadata line - larger and clearer
        std::ostringstream meta;
        meta << "Generated: " << getCurrentTimestamp() 
             << "  |  Duration: " << std::fixed << std::setprecision(2) << duration_s << "s"
             << "  |  Samples: " << sample_count;
        cv::putText(img, meta.str(), {MARGIN_LEFT, y}, kFontBold, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        
        // Bold separator line
        y += 18;
        cv::line(img, {MARGIN_LEFT, y}, {g_window_width - MARGIN_RIGHT, y}, COLOR_ACCENT, 3);
        y += SECTION_SPACING;
    }
    
    void drawAbstract(cv::Mat& img, int& y, const AnalysisResults& res) {
        // Section label - larger
        cv::putText(img, "ABSTRACT", {MARGIN_LEFT, y}, kFontBold, 0.60, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 12;
        cv::line(img, {MARGIN_LEFT, y}, {MARGIN_LEFT + 110, y}, COLOR_ACCENT, 2);
        y += 30;
        
        // Key findings summary - concise and clear
        std::string summary;
        summary = "Max Speed: " + fmt(res.max_global_speed, 1) + " um/s | ";
        
        if (res.low_speed_peak_count > 0) {
            summary += "Low-Speed Peaks: " + std::to_string(res.low_speed_peak_count) + " | ";
            if (res.low_speed_peak_count >= 2) {
                summary += "Freq: " + fmt(res.dominant_frequency_hz, 1) + " Hz | ";
            }
        }
        
        if (res.has_start_stop_motion) {
            summary += "High-Speed Peaks: " + std::to_string(res.peak_count) + " | ";
        }
        
        summary += "Stiffness: " + fmt(res.equiv_stiffness_n_m, 0) + " N/m";
        
        cv::putText(img, summary, {MARGIN_LEFT + 10, y}, kFontBold, 0.45, COLOR_DATA_1, 1, cv::LINE_AA);
        y += SECTION_SPACING;
    }
    
    void drawMethodology(cv::Mat& img, int& y) {
        cv::putText(img, "1. METHODOLOGY", {MARGIN_LEFT, y}, kFontBold, 0.55, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 8;
        cv::line(img, {MARGIN_LEFT, y}, {MARGIN_LEFT + 180, y}, COLOR_ACCENT, 2);
        y += 28;
        
        // Two-column layout for methodology
        int col_width = (contentWidth() - 30) / 2;
        int col2_x = MARGIN_LEFT + col_width + 30;
        int start_y = y;
        
        // Left column - Data Acquisition
        cv::putText(img, "1.1 Data Acquisition", {MARGIN_LEFT, y}, kFontBold, 0.48, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 24;
        cv::putText(img, "Sensor: DVS (Dynamic Vision Sensor)", {MARGIN_LEFT + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "Temporal Resolution: ~1 us", {MARGIN_LEFT + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "Spatial Resolution: 1.08 um/px", {MARGIN_LEFT + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "Tracking: Harris corners + KLT", {MARGIN_LEFT + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        
        // Right column - Signal Processing
        y = start_y;
        cv::putText(img, "1.2 Signal Processing", {col2_x, y}, kFontBold, 0.48, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 24;
        cv::putText(img, "Time Surface: Exponential decay", {col2_x + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "Feature Tracker: Pyramidal LK", {col2_x + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "Velocity: Numerical differentiation", {col2_x + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 20;
        cv::putText(img, "ZUPT: Zero-velocity update", {col2_x + 10, y}, kFont, 0.42, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        
        y = std::max(y, start_y + 110);
        y += SECTION_SPACING;
    }
    
    void drawResultsSection(cv::Mat& img, int& y, 
                           const std::vector<MotionSample>& samples,
                           const std::vector<float>& times,
                           const std::vector<float>& vx,
                           const std::vector<float>& vy,
                           const std::vector<float>& speed,
                           const AnalysisResults& res) {
        cv::putText(img, "2. RESULTS", {MARGIN_LEFT, y}, kFontBold, 0.60, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 12;
        cv::line(img, {MARGIN_LEFT, y}, {MARGIN_LEFT + 130, y}, COLOR_ACCENT, 2);
        y += SECTION_SPACING;
    }
    
    void drawTrajectoryFigure(cv::Mat& img, int& y, const std::vector<MotionSample>& samples) {
        // Figure title - larger
        cv::putText(img, "Fig 1: Spatial Trajectory (X-Y Displacement)", {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 30;
        
        // Create trajectory plot
        cv::Mat traj_img(kTrajH, kTrajW, CV_8UC3, COLOR_BG);
        
        const int x0 = kTrajLeft, x1 = kTrajW - kTrajRight;
        const int y0_plot = kTrajTop, y1_plot = kTrajH - kTrajBottom;
        
        // Plot area background
        cv::rectangle(traj_img, {x0, y0_plot}, {x1, y1_plot}, cv::Scalar(250, 250, 252), cv::FILLED);
        
        if (samples.size() >= 2) {
            float xmin = samples.front().x_um, xmax = samples.front().x_um;
            float ymin = samples.front().y_um, ymax = samples.front().y_um;
            for (const auto& m : samples) {
                xmin = std::min(xmin, m.x_um); xmax = std::max(xmax, m.x_um);
                ymin = std::min(ymin, m.y_um); ymax = std::max(ymax, m.y_um);
            }
            
            constexpr float kMinHalfSpanUm = 20.0f;
            const float cx = 0.5f * (xmin + xmax);
            const float cy = 0.5f * (ymin + ymax);
            float half = std::max({0.52f * (xmax - xmin), 0.52f * (ymax - ymin), kMinHalfSpanUm});
            xmin = cx - half; xmax = cx + half;
            ymin = cy - half; ymax = cy + half;
            
            auto map = [&](float x, float y) {
                const float nx = (x - xmin) / (xmax - xmin);
                const float ny = (y - ymin) / (ymax - ymin);
                return cv::Point(x0 + static_cast<int>(nx * (x1 - x0)),
                                y1_plot - static_cast<int>(ny * (y1_plot - y0_plot)));
            };
            
            // Grid
            const double xstep = niceStep(xmax - xmin, 5);
            const double ystep = niceStep(ymax - ymin, 5);
            
            for (double xv = std::ceil(xmin / xstep) * xstep; xv <= xmax; xv += xstep) {
                const int px = map(static_cast<float>(xv), ymin).x;
                cv::line(traj_img, {px, y0_plot}, {px, y1_plot}, COLOR_GRID, 1, cv::LINE_AA);
                centeredText(traj_img, fmt(xv, 1), px, y1_plot + 18, 0.32, COLOR_TEXT_SECONDARY, 1);
            }
            for (double yv = std::ceil(ymin / ystep) * ystep; yv <= ymax; yv += ystep) {
                const int py = map(xmin, static_cast<float>(yv)).y;
                cv::line(traj_img, {x0, py}, {x1, py}, COLOR_GRID, 1, cv::LINE_AA);
                rightAlignedText(traj_img, fmt(yv, 1), x0 - 8, py + 4, 0.32, COLOR_TEXT_SECONDARY, 1);
            }
            
            // Frame
            cv::rectangle(traj_img, {x0, y0_plot}, {x1, y1_plot}, COLOR_BORDER, 1, cv::LINE_AA);
            
            // Trajectory - uniform blue color for consistent visualization
            for (size_t i = 1; i < samples.size(); ++i) {
                cv::line(traj_img, map(samples[i - 1].x_um, samples[i - 1].y_um),
                        map(samples[i].x_um, samples[i].y_um), COLOR_DATA_3, 2, cv::LINE_AA);
            }
            
            // Start and end markers
            const cv::Point p_start = map(samples.front().x_um, samples.front().y_um);
            const cv::Point p_end = map(samples.back().x_um, samples.back().y_um);
            cv::circle(traj_img, p_start, 6, COLOR_DATA_3, -1, cv::LINE_AA);
            cv::circle(traj_img, p_start, 6, COLOR_TEXT_PRIMARY, 2, cv::LINE_AA);
            cv::circle(traj_img, p_end, 6, COLOR_DATA_2, -1, cv::LINE_AA);
            cv::circle(traj_img, p_end, 6, COLOR_TEXT_PRIMARY, 2, cv::LINE_AA);
            
            // Legend
            int lx = x1 - 90, ly = y0_plot + 20;
            cv::circle(traj_img, {lx, ly}, 4, COLOR_DATA_3, -1, cv::LINE_AA);
            cv::putText(traj_img, "Start", {lx + 12, ly + 4}, kFont, 0.32, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
            cv::circle(traj_img, {lx, ly + 18}, 4, COLOR_DATA_2, -1, cv::LINE_AA);
            cv::putText(traj_img, "End", {lx + 12, ly + 22}, kFont, 0.32, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        }
        
        // Axis labels
        centeredText(traj_img, "X Displacement (um)", (x0 + x1) / 2, kTrajH - 12, 0.38, COLOR_TEXT_PRIMARY, 1);
        putVerticalText(traj_img, "Y Displacement (um)", {12, (y0_plot + y1_plot) / 2 - 60}, 0.38, COLOR_TEXT_PRIMARY);
        
        // Embed plot
        int embed_x = MARGIN_LEFT + (contentWidth() - kTrajW) / 2;
        cv::Rect roi(embed_x, y, kTrajW, kTrajH);
        if (roi.x >= 0 && roi.y >= 0 && roi.x + roi.width <= img.cols && roi.y + roi.height <= img.rows) {
            traj_img.copyTo(img(roi));
        }
        y += kTrajH + 10;
        
        // Figure caption - simplified
        cv::putText(img, "Motion trajectory in uniform blue. Start (dark blue circle) to end (light blue circle).",
                   {MARGIN_LEFT + 20, y}, kFont, 0.42, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        y += SECTION_SPACING;
    }
    
    void drawVelocityPanel(cv::Mat& img, int x, int y, int w, int h,
                          const std::vector<MotionSample>& samples,
                          const std::vector<float>& times,
                          const std::vector<float>& data,
                          const std::string& title,
                          const std::string& ylabel,
                          cv::Scalar color, bool is_signed) {
        // Panel background
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_HEADER_BG, cv::FILLED);
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_BORDER, 1, cv::LINE_AA);
        
        // Title
        cv::putText(img, title, {x + 12, y + 22}, kFontBold, 0.38, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        
        if (samples.size() < 2) return;
        
        int margin_l = 55, margin_r = 15, margin_t = 35, margin_b = 35;
        int px = x + margin_l, py = y + margin_t;
        int pw = w - margin_l - margin_r, ph = h - margin_t - margin_b;
        
        // Plot area
        cv::rectangle(img, {px, py}, {px + pw, py + ph}, COLOR_BG, cv::FILLED);
        cv::rectangle(img, {px, py}, {px + pw, py + ph}, COLOR_BORDER, 1, cv::LINE_AA);
        
        // Data range
        float t0 = times.front(), t1 = times.back();
        float v_min = is_signed ? *std::min_element(data.begin(), data.end()) : 0.0f;
        float v_max = *std::max_element(data.begin(), data.end());
        float v_pad = (v_max - v_min) * 0.1f;
        v_min -= v_pad; v_max += v_pad;
        if (v_max - v_min < 0.1f) { v_max += 0.05f; v_min -= 0.05f; }
        
        auto map = [&](float t, float v) {
            float nx = (t - t0) / (t1 - t0);
            float ny = (v - v_min) / (v_max - v_min);
            return cv::Point(px + static_cast<int>(nx * pw),
                            py + ph - static_cast<int>(ny * ph));
        };
        
        // Grid
        double tstep = niceStep(t1 - t0, 4);
        for (double tv = std::ceil(t0 / tstep) * tstep; tv <= t1; tv += tstep) {
            int gx = map(static_cast<float>(tv), v_min).x;
            cv::line(img, {gx, py}, {gx, py + ph}, COLOR_GRID, 1, cv::LINE_AA);
            centeredText(img, fmt(tv, 1), gx, py + ph + 15, 0.30, COLOR_TEXT_SECONDARY, 1);
        }
        
        double vstep = niceStep(v_max - v_min, 4);
        for (double vv = std::ceil(v_min / vstep) * vstep; vv <= v_max; vv += vstep) {
            int gy = map(t0, static_cast<float>(vv)).y;
            cv::line(img, {px, gy}, {px + pw, gy}, COLOR_GRID, 1, cv::LINE_AA);
            rightAlignedText(img, fmt(vv, 1), px - 5, gy + 3, 0.30, COLOR_TEXT_SECONDARY, 1);
        }
        
        // Zero line if applicable
        if (is_signed && v_min < 0 && v_max > 0) {
            int y0_line = map(t0, 0.0f).y;
            for (int xi = px; xi < px + pw; xi += 6) {
                cv::line(img, {xi, y0_line}, {std::min(xi + 3, px + pw), y0_line}, 
                        cv::Scalar(180, 180, 190), 1, cv::LINE_AA);
            }
        }
        
        // Plot curve
        std::vector<cv::Point> poly;
        for (size_t i = 0; i < samples.size(); ++i) {
            poly.push_back(map(times[i], data[i]));
        }
        
        // Fill area
        if (poly.size() >= 2) {
            std::vector<std::vector<cv::Point>> fillpts;
            std::vector<cv::Point> fill_poly = poly;
            int y_base = is_signed && v_min < 0 && v_max > 0 ? map(t0, 0.0f).y : py + ph;
            fill_poly.push_back({poly.back().x, y_base});
            fill_poly.push_back({poly.front().x, y_base});
            fillpts.push_back(fill_poly);
            
            cv::Mat overlay = img.clone();
            cv::fillPoly(overlay, fillpts, color * 0.2 + COLOR_BG * 0.8, cv::LINE_AA);
            cv::addWeighted(overlay, 0.3, img, 0.7, 0, img);
        }
        
        // Draw line
        for (size_t i = 1; i < poly.size(); ++i) {
            cv::line(img, poly[i-1], poly[i], color, 2, cv::LINE_AA);
        }
        
        // Y-axis label
        putVerticalText(img, ylabel, {x + 5, y + h/2 + 30}, 0.32, COLOR_TEXT_SECONDARY);
    }
    
    void drawCombinedVelocityPanel(cv::Mat& img, int x, int y, int w, int h,
                                   const std::vector<MotionSample>& samples,
                                   const std::vector<float>& times,
                                   const std::vector<float>& vx,
                                   const std::vector<float>& vy,
                                   const std::string& title,
                                   cv::Scalar color_vx, cv::Scalar color_vy) {
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_HEADER_BG, cv::FILLED);
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_BORDER, 1, cv::LINE_AA);
        cv::putText(img, title, {x + 12, y + 22}, kFontBold, 0.38, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        
        if (samples.size() < 2) return;
        
        int margin_l = 55, margin_r = 15, margin_t = 35, margin_b = 35;
        int px = x + margin_l, py = y + margin_t;
        int pw = w - margin_l - margin_r, ph = h - margin_t - margin_b;
        
        cv::rectangle(img, {px, py}, {px + pw, py + ph}, COLOR_BG, cv::FILLED);
        cv::rectangle(img, {px, py}, {px + pw, py + ph}, COLOR_BORDER, 1, cv::LINE_AA);
        
        float t0 = times.front(), t1 = times.back();
        float v_min = std::min(*std::min_element(vx.begin(), vx.end()),
                               *std::min_element(vy.begin(), vy.end()));
        float v_max = std::max(*std::max_element(vx.begin(), vx.end()),
                               *std::max_element(vy.begin(), vy.end()));
        float v_pad = (v_max - v_min) * 0.1f;
        v_min -= v_pad; v_max += v_pad;
        
        auto map = [&](float t, float v) {
            float nx = (t - t0) / (t1 - t0);
            float ny = (v - v_min) / (v_max - v_min);
            return cv::Point(px + static_cast<int>(nx * pw),
                            py + ph - static_cast<int>(ny * ph));
        };
        
        // Grid
        double tstep = niceStep(t1 - t0, 4);
        for (double tv = std::ceil(t0 / tstep) * tstep; tv <= t1; tv += tstep) {
            int gx = map(static_cast<float>(tv), v_min).x;
            cv::line(img, {gx, py}, {gx, py + ph}, COLOR_GRID, 1, cv::LINE_AA);
        }
        double vstep = niceStep(v_max - v_min, 4);
        for (double vv = std::ceil(v_min / vstep) * vstep; vv <= v_max; vv += vstep) {
            int gy = map(t0, static_cast<float>(vv)).y;
            cv::line(img, {px, gy}, {px + pw, gy}, COLOR_GRID, 1, cv::LINE_AA);
        }
        
        // Zero line
        if (v_min < 0 && v_max > 0) {
            int y0_line = map(t0, 0.0f).y;
            for (int xi = px; xi < px + pw; xi += 6) {
                cv::line(img, {xi, y0_line}, {std::min(xi + 3, px + pw), y0_line}, 
                        cv::Scalar(180, 180, 190), 1, cv::LINE_AA);
            }
        }
        
        // Plot both curves
        for (size_t i = 1; i < samples.size(); ++i) {
            cv::Point p1x = map(times[i-1], vx[i-1]);
            cv::Point p2x = map(times[i], vx[i]);
            cv::Point p1y = map(times[i-1], vy[i-1]);
            cv::Point p2y = map(times[i], vy[i]);
            cv::line(img, p1x, p2x, color_vx, 2, cv::LINE_AA);
            cv::line(img, p1y, p2y, color_vy, 2, cv::LINE_AA);
        }
        
        // Legend
        int lx = px + pw - 70, ly = py + 10;
        cv::line(img, {lx, ly}, {lx + 15, ly}, color_vx, 2, cv::LINE_AA);
        cv::putText(img, "v_x", {lx + 20, ly + 3}, kFont, 0.32, color_vx, 1, cv::LINE_AA);
        cv::line(img, {lx, ly + 15}, {lx + 15, ly + 15}, color_vy, 2, cv::LINE_AA);
        cv::putText(img, "v_y", {lx + 20, ly + 18}, kFont, 0.32, color_vy, 1, cv::LINE_AA);
        
        putVerticalText(img, "Velocity (um/s)", {x + 5, y + h/2 + 40}, 0.32, COLOR_TEXT_SECONDARY);
    }
    
    // Academic-style subplot with full axis labels
    void drawAcademicSubplot(cv::Mat& img, int x, int y, int w, int h,
                            const std::vector<MotionSample>& samples,
                            const std::vector<float>& times,
                            const std::vector<float>& data,
                            const std::string& title,
                            const std::string& ylabel,
                            const std::string& xlabel,
                            cv::Scalar line_color,
                            bool show_x_labels = true) {
        // Optimized margins for better plot area
        int margin_left = 60;      // Space for Y-axis label
        int margin_right = 15;
        int margin_top = 35;       // Space for title
        int margin_bottom = 45;    // Space for X-axis label
        
        int plot_x = x + margin_left;
        int plot_y = y + margin_top;
        int plot_w = w - margin_left - margin_right;
        int plot_h = h - margin_top - margin_bottom;
        
        // Background
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_BG, cv::FILLED);
        cv::rectangle(img, {x, y}, {x + w, y + h}, COLOR_BORDER, 1, cv::LINE_AA);
        
        if (samples.size() < 2 || times.size() < 2 || data.size() < 2) {
            centeredText(img, "No data", x + w/2, y + h/2, 0.5, COLOR_TEXT_SECONDARY, 1);
            return;
        }
        
        // Use full time range (no windowing)
        float t0 = times.front();
        float t1 = times.back();
        
        // Find data range
        float v_min = *std::min_element(data.begin(), data.end());
        float v_max = *std::max_element(data.begin(), data.end());
        
        // Add padding to y range
        float v_range = v_max - v_min;
        if (v_range < 0.1f) v_range = 0.1f;
        float v_pad = v_range * 0.1f;
        v_min -= v_pad;
        v_max += v_pad;
        
        auto map_point = [&](float t, float v) {
            float nx = (t - t0) / (t1 - t0);
            float ny = (v - v_min) / (v_max - v_min);
            return cv::Point(plot_x + static_cast<int>(nx * plot_w),
                           plot_y + plot_h - static_cast<int>(ny * plot_h));
        };
        
        // Plot background
        cv::rectangle(img, {plot_x, plot_y}, {plot_x + plot_w, plot_y + plot_h}, 
                     cv::Scalar(252, 252, 252), cv::FILLED);
        
        // Grid lines
        double t_step = niceStep(t1 - t0, 6);
        for (double tv = std::ceil(t0 / t_step) * t_step; tv <= t1; tv += t_step) {
            int gx = map_point(static_cast<float>(tv), v_min).x;
            cv::line(img, {gx, plot_y}, {gx, plot_y + plot_h}, COLOR_GRID, 1, cv::LINE_AA);
        }
        
        double v_step = niceStep(v_max - v_min, 4);
        for (double vv = std::ceil(v_min / v_step) * v_step; vv <= v_max; vv += v_step) {
            int gy = map_point(t0, static_cast<float>(vv)).y;
            cv::line(img, {plot_x, gy}, {plot_x + plot_w, gy}, COLOR_GRID, 1, cv::LINE_AA);
        }
        
        // Zero line (if applicable)
        if (v_min < 0 && v_max > 0) {
            int y0_line = map_point(t0, 0.0f).y;
            cv::line(img, {plot_x, y0_line}, {plot_x + plot_w, y0_line}, 
                    cv::Scalar(150, 150, 150), 2, cv::LINE_AA);
        }
        
        // Plot frame
        cv::rectangle(img, {plot_x, plot_y}, {plot_x + plot_w, plot_y + plot_h}, 
                     COLOR_TEXT_PRIMARY, 2, cv::LINE_AA);
        
        // Plot all data
        std::vector<cv::Point> points;
        for (size_t i = 0; i < data.size() && i < times.size(); ++i) {
            points.push_back(map_point(times[i], data[i]));
        }
        for (size_t i = 1; i < points.size(); ++i) {
            if (points[i-1].x >= plot_x && points[i].x <= plot_x + plot_w &&
                points[i-1].y >= plot_y && points[i-1].y <= plot_y + plot_h &&
                points[i].y >= plot_y && points[i].y <= plot_y + plot_h) {
                cv::line(img, points[i-1], points[i], line_color, 2, cv::LINE_AA);
            }
        }
        
        // Title (top center)
        centeredText(img, title, x + w/2, y + 25, 0.42, COLOR_TEXT_PRIMARY, 1);
        
        // Y-axis label (horizontal, above Y-axis)
        putYAxisLabel(img, ylabel, {plot_x - 5, plot_y - 8}, 0.36, COLOR_TEXT_PRIMARY);
        
        // X-axis label (bottom center)
        if (show_x_labels) {
            centeredText(img, xlabel, x + w/2, y + h - 10, 0.38, COLOR_TEXT_PRIMARY, 1);
        }
        
        // Y-axis tick labels
        for (double vv = std::ceil(v_min / v_step) * v_step; vv <= v_max; vv += v_step) {
            int gy = map_point(t0, static_cast<float>(vv)).y;
            if (gy >= plot_y && gy <= plot_y + plot_h) {
                rightAlignedText(img, fmt(vv, 1), plot_x - 8, gy + 4, 0.32, COLOR_TEXT_SECONDARY, 1);
            }
        }
        
        // X-axis tick labels
        for (double tv = std::ceil(t0 / t_step) * t_step; tv <= t1; tv += t_step) {
            int gx = map_point(static_cast<float>(tv), v_min).x;
            if (gx >= plot_x && gx <= plot_x + plot_w) {
                centeredText(img, fmt(tv, 1), gx, plot_y + plot_h + 18, 0.32, COLOR_TEXT_SECONDARY, 1);
            }
        }
    }

    void drawVelocityFigures(cv::Mat& img, int& y,
                            const std::vector<MotionSample>& samples,
                            const std::vector<float>& times,
                            const std::vector<float>& vx,
                            const std::vector<float>& vy,
                            const std::vector<float>& speed,
                            const AnalysisResults& res) {
        cv::putText(img, "Fig 2: Velocity-Time Characteristics", 
                   {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 35;
        
        // Three subplots - taller for better visualization
        int plot_w = contentWidth();
        int plot_h = 220;      // Increased height for better aspect ratio
        int plot_gap = 25;     // Slightly reduced gap
        
        // (a) Velocity Magnitude |v|
        drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, times, speed,
                           "(a) Velocity Magnitude", "|v| (um/s)", "Time (s)", 
                           COLOR_DATA_1, false);
        y += plot_h + plot_gap;
        
        // (b) X-component vx
        drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, times, vx,
                           "(b) Horizontal Velocity Component", "v_x (um/s)", "Time (s)", 
                           COLOR_DATA_2, false);
        y += plot_h + plot_gap;
        
        // (c) Y-component vy - show x labels only on the bottom one
        drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, times, vy,
                           "(c) Vertical Velocity Component", "v_y (um/s)", "Time (s)", 
                           COLOR_DATA_3, true);
        y += plot_h + 25;
        
        // Figure caption
        cv::putText(img, "Figure 2. Velocity-time curves showing (a) total speed magnitude, "
                        "(b) horizontal component, and (c) vertical component.",
                   {MARGIN_LEFT + 20, y}, kFont, 0.42, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        y += SECTION_SPACING;
    }

    void drawAccelerationFigures(cv::Mat& img, int& y,
                                  const std::vector<MotionSample>& samples,
                                  const std::vector<float>& times,
                                  const std::vector<float>& vx,
                                  const std::vector<float>& vy,
                                  const std::vector<float>& speed) {
        // Calculate acceleration from velocity derivatives
        std::vector<float> ax, ay, a_mag, a_times;
        if (times.size() >= 2) {
            for (size_t i = 1; i < times.size(); ++i) {
                float dt = times[i] - times[i-1];
                if (dt > 1e-6f) {
                    float dvx = (vx[i] - vx[i-1]) / dt;
                    float dvy = (vy[i] - vy[i-1]) / dt;
                    ax.push_back(dvx);
                    ay.push_back(dvy);
                    a_mag.push_back(std::sqrt(dvx*dvx + dvy*dvy));
                    a_times.push_back(times[i]);
                }
            }
        }

        cv::putText(img, "Fig 3: Acceleration-Time Characteristics",
                   {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 35;
        
        int plot_w = contentWidth();
        int plot_h = 220;
        int plot_gap = 25;

        if (a_times.size() >= 2) {
            // (a) Acceleration Magnitude |a|
            drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, a_times, a_mag,
                               "(a) Acceleration Magnitude", "|a| (um/s^2)", "Time (s)",
                               COLOR_DATA_4, false);
            y += plot_h + plot_gap;

            // (b) X-component ax
            drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, a_times, ax,
                               "(b) Horizontal Acceleration Component", "a_x (um/s^2)", "Time (s)",
                               COLOR_DATA_5, false);
            y += plot_h + plot_gap;

            // (c) Y-component ay - show x labels only on the bottom one
            drawAcademicSubplot(img, MARGIN_LEFT, y, plot_w, plot_h, samples, a_times, ay,
                               "(c) Vertical Acceleration Component", "a_y (um/s^2)", "Time (s)",
                               COLOR_DATA_1, true);
            y += plot_h + 25;
        } else {
            cv::putText(img, "Insufficient data for acceleration curves",
                       {MARGIN_LEFT + 50, y + 100}, kFont, 0.45, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
            y += 3 * (plot_h + plot_gap);
        }

        // Figure caption
        cv::putText(img, "Figure 3. Acceleration-time curves showing (a) total magnitude, "
                        "(b) horizontal component, and (c) vertical component (numerical derivative).",
                   {MARGIN_LEFT + 20, y}, kFont, 0.42, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        y += SECTION_SPACING;
    }

    void drawDataTable(cv::Mat& img, int& y, const AnalysisResults& res) {
        // Table parameters
        int table_x = MARGIN_LEFT + 40;
        int col1_w = 280, col2_w = 140, col3_w = 140, col4_w = 140;
        int row_h = 28;
        int table_w = col1_w + col2_w + col3_w + col4_w;
        
        struct Row {
            std::string param, value, unit, category;
            bool highlight;
            bool is_na;
        };
        
        auto drawTableHeader = [&](int& cy) {
            cv::rectangle(img, {table_x, cy}, {table_x + table_w, cy + row_h}, COLOR_ACCENT, cv::FILLED);
            cv::putText(img, "Parameter", {table_x + 10, cy + 20}, kFontBold, 0.42, COLOR_BG, 1, cv::LINE_AA);
            cv::putText(img, "Value", {table_x + col1_w + 25, cy + 20}, kFontBold, 0.42, COLOR_BG, 1, cv::LINE_AA);
            cv::putText(img, "Unit", {table_x + col1_w + col2_w + 35, cy + 20}, kFontBold, 0.42, COLOR_BG, 1, cv::LINE_AA);
            cv::putText(img, "Category", {table_x + col1_w + col2_w + col3_w + 20, cy + 20}, kFontBold, 0.42, COLOR_BG, 1, cv::LINE_AA);
        };
        
        auto drawTableRows = [&](std::vector<Row>& rows, int& cy, int start_y) {
            for (size_t i = 0; i < rows.size(); ++i) {
                cy += row_h;
                cv::Scalar bg_color = (i % 2 == 0) ? COLOR_BG : COLOR_HEADER_BG;
                if (rows[i].highlight) bg_color = cv::Scalar(255, 248, 240);
                if (rows[i].is_na) bg_color = cv::Scalar(245, 245, 245);
                
                cv::rectangle(img, {table_x, cy}, {table_x + table_w, cy + row_h}, bg_color, cv::FILLED);
                cv::line(img, {table_x, cy + row_h}, {table_x + table_w, cy + row_h}, COLOR_BORDER, 1);
                
                cv::Scalar param_color = rows[i].is_na ? cv::Scalar(150, 150, 150) :
                                        (rows[i].highlight ? COLOR_DATA_1 : COLOR_TEXT_PRIMARY);
                cv::putText(img, rows[i].param, {table_x + 10, cy + 20}, kFontBold, 0.40,
                           param_color, 1, cv::LINE_AA);
                
                cv::Scalar value_color = rows[i].is_na ? cv::Scalar(150, 150, 150) : COLOR_TEXT_PRIMARY;
                cv::putText(img, rows[i].value, {table_x + col1_w + 10, cy + 20}, kFont, 0.40,
                           value_color, 1, cv::LINE_AA);
                
                putUnitText(img, rows[i].unit, {table_x + col1_w + col2_w + 10, cy + 20}, 0.40,
                            COLOR_TEXT_SECONDARY);
                cv::putText(img, rows[i].category, {table_x + col1_w + col2_w + col3_w + 10, cy + 20},
                           kFont, 0.40, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
            }
            
            // Vertical lines
            cv::line(img, {table_x, start_y}, {table_x, cy + row_h}, COLOR_BORDER, 1);
            cv::line(img, {table_x + col1_w, start_y}, {table_x + col1_w, cy + row_h}, COLOR_BORDER, 1);
            cv::line(img, {table_x + col1_w + col2_w, start_y}, {table_x + col1_w + col2_w, cy + row_h}, COLOR_BORDER, 1);
            cv::line(img, {table_x + col1_w + col2_w + col3_w, start_y}, {table_x + col1_w + col2_w + col3_w, cy + row_h}, COLOR_BORDER, 1);
            cv::line(img, {table_x + table_w, start_y}, {table_x + table_w, cy + row_h}, COLOR_BORDER, 1);
        };
        
        // ==================== TABLE 1: LOW-SPEED MOTION (speed < 10 um/s) ====================
        cv::putText(img, "Table 1: Low-Speed Motion Parameters (speed < 20 um/s)",
                   {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 30;
        
        int cy1 = y;
        drawTableHeader(cy1);
        
        std::vector<Row> stable_rows = {
            // Displacement range (low-speed only)
            {"X Disp. Range (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_x_min_um, 1) + " ~ " + fmt(res.low_speed_x_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_stable_motion},
            {"Y Disp. Range (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_y_min_um, 1) + " ~ " + fmt(res.low_speed_y_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_stable_motion},
            {"Total Disp. (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_total_disp_min_um, 1) + " ~ " + fmt(res.low_speed_total_disp_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_stable_motion},
            // Velocity range (low-speed only)
            {"Vx Range (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_vx_min, 2) + " ~ " + fmt(res.low_speed_vx_max, 2) : "N/A", "um/s", "Velocity", false, !res.has_stable_motion},
            {"Vy Range (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_vy_min, 2) + " ~ " + fmt(res.low_speed_vy_max, 2) : "N/A", "um/s", "Velocity", false, !res.has_stable_motion},
            {"Speed Range (<10 um/s)", res.has_stable_motion ? fmt(res.low_speed_min, 2) + " ~ " + fmt(res.low_speed_max, 2) : "N/A", "um/s", "Velocity", false, !res.has_stable_motion},
            // Stability metrics (from all data, but shown here for reference)
            {"Speed Std. Dev.", fmt(res.speed_std, 2), "um/s", "Statistics", false, false},
            {"Vx Std. Dev.", fmt(res.vx_std, 2), "um/s", "Statistics", false, false},
            {"Vy Std. Dev.", fmt(res.vy_std, 2), "um/s", "Statistics", false, false},
            // Frequency analysis (only if low-speed peaks exist)
            {"Low-Speed Peak Count", res.low_speed_peak_count > 0 ? std::to_string(res.low_speed_peak_count) : "N/A", "-", "Frequency", false, res.low_speed_peak_count == 0},
            {"Dominant Frequency", res.low_speed_peak_count >= 2 ? fmt(res.dominant_frequency_hz, 1) : "N/A", "Hz", "Frequency", true, res.low_speed_peak_count < 2},
            {"Frequency Range", res.low_speed_peak_count >= 2 ? fmt(res.min_frequency_hz, 1) + " ~ " + fmt(res.max_frequency_hz, 1) : "N/A", "Hz", "Frequency", false, res.low_speed_peak_count < 2},
        };
        
        drawTableRows(stable_rows, cy1, y);
        y = cy1 + row_h + 15;
        
        // ==================== TABLE 2: HIGH-SPEED MOTION (speed >= 10 um/s) ====================
        y += 20;
        cv::putText(img, "Table 2: High-Speed Motion Parameters (speed >= 20 um/s)",
                   {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 30;
        
        int cy2 = y;
        drawTableHeader(cy2);
        
        std::vector<Row> start_stop_rows = {
            // High-speed displacement range (only high-speed segments)
            {"X Disp. Range (>=10 um/s)", res.has_start_stop_motion ? fmt(res.high_speed_x_min_um, 1) + " ~ " + fmt(res.high_speed_x_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_start_stop_motion},
            {"Y Disp. Range (>=10 um/s)", res.has_start_stop_motion ? fmt(res.high_speed_y_min_um, 1) + " ~ " + fmt(res.high_speed_y_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_start_stop_motion},
            {"Total Disp. (>=10 um/s)", res.has_start_stop_motion ? fmt(res.high_speed_total_disp_min_um, 1) + " ~ " + fmt(res.high_speed_total_disp_max_um, 1) : "N/A", "um", "Kinematics", false, !res.has_start_stop_motion},
            // Basic info
            {"High-Speed Peak Count", res.has_start_stop_motion ? std::to_string(res.peak_count) : "N/A", "-", "Start-Stop", true, !res.has_start_stop_motion},
            // Per-peak parameters (only if high-speed peaks exist)
            {"Max Peak Speed", res.has_start_stop_motion ? fmt(res.max_speed, 1) : "N/A", "um/s", "Start-Stop", true, !res.has_start_stop_motion},
            {"Avg Peak X Displacement", res.has_start_stop_motion ? fmt(res.avg_peak_x_displacement_um, 1) : "N/A", "um", "Start-Stop", false, !res.has_start_stop_motion},
            {"Avg Peak Total Disp.", res.has_start_stop_motion ? fmt(res.avg_peak_total_displacement_um, 1) : "N/A", "um", "Start-Stop", false, !res.has_start_stop_motion},
            // vy direction analysis: positive vy (rising) vs negative vy (falling)
            {"Rising Peaks (vy>0)", res.has_start_stop_motion ? std::to_string(res.rise_peak_count) : "N/A", "-", "Vy-Direction", false, !res.has_start_stop_motion},
            {"Avg. Rise Time (vy>0)", res.rise_peak_count > 0 ? fmt(res.avg_rise_time_ms, 1) : "N/A", "ms", "Vy-Direction", true, res.rise_peak_count == 0},
            {"Avg Y Disp. Upward", res.rise_peak_count > 0 ? fmt(res.avg_rise_y_displacement_um, 1) : "N/A", "um", "Vy-Direction", false, res.rise_peak_count == 0},
            {"Y Up Disp. Max", res.rise_peak_count > 0 ? fmt(res.y_up_disp_max_um, 1) : "N/A", "um", "Vy-Direction", false, res.rise_peak_count == 0},
            {"Y Up Disp. Min", res.rise_peak_count > 0 ? fmt(res.y_up_disp_min_um, 1) : "N/A", "um", "Vy-Direction", true, res.rise_peak_count == 0},
            {"Falling Peaks (vy<0)", res.has_start_stop_motion ? std::to_string(res.fall_peak_count) : "N/A", "-", "Vy-Direction", false, !res.has_start_stop_motion},
            {"Avg. Fall Time (vy<0)", res.fall_peak_count > 0 ? fmt(res.avg_fall_time_ms, 1) : "N/A", "ms", "Vy-Direction", true, res.fall_peak_count == 0},
            {"Avg Y Disp. Downward", res.fall_peak_count > 0 ? fmt(res.avg_fall_y_displacement_um, 1) : "N/A", "um", "Vy-Direction", false, res.fall_peak_count == 0},
            {"Y Down Disp. Max", res.fall_peak_count > 0 ? fmt(res.y_down_disp_max_um, 1) : "N/A", "um", "Vy-Direction", false, res.fall_peak_count == 0},
            {"Y Down Disp. Min", res.fall_peak_count > 0 ? fmt(res.y_down_disp_min_um, 1) : "N/A", "um", "Vy-Direction", true, res.fall_peak_count == 0},
            // Acceleration (only calculated when high-speed peaks exist, i.e., v >= 20 um/s)
            {"Ax Accel. (max/min)", res.has_start_stop_motion ? fmt(res.max_ax, 0) + " / " + fmt(res.min_ax, 0) : "N/A", "um/s^2", "Dynamics", false, !res.has_start_stop_motion},
            {"Ay Accel. (max/min)", res.has_start_stop_motion ? fmt(res.max_ay, 0) + " / " + fmt(res.min_ay, 0) : "N/A", "um/s^2", "Dynamics", false, !res.has_start_stop_motion},
        };
        
        drawTableRows(start_stop_rows, cy2, y);
        y = cy2 + row_h + 15;
        
        // ==================== TABLE 3: COMMON MECHANICAL PARAMETERS ====================
        y += 20;
        cv::putText(img, "Table 3: Common Mechanical Parameters",
                   {MARGIN_LEFT, y}, kFontBold, 0.50, COLOR_TEXT_PRIMARY, 1, cv::LINE_AA);
        y += 30;
        
        int cy3 = y;
        drawTableHeader(cy3);
        
        std::vector<Row> common_rows = {
            {"Equivalent Stiffness", fmt(res.equiv_stiffness_n_m, 0), "N/m", "Mechanical", true, false},
            {"Damping Ratio", fmt(res.equiv_damping_ratio, 3), "-", "Mechanical", true, false},
        };
        
        drawTableRows(common_rows, cy3, y);
        y = cy3 + row_h + 20;
        
        // Caption
        cv::putText(img, "N/A = No corresponding motion type detected in the data.",
                   {MARGIN_LEFT + 20, y}, kFont, 0.40, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        y += SECTION_SPACING;
    }

    // Smooth scrolling parameters
    const double SCROLL_SPEED = 2.5;
    const int LINE_HEIGHT = 40;

    struct ScrollbarGeom {
        int track_x0 = 0;
        int track_x1 = 0;
        int thumb_y0 = 0;
        int thumb_y1 = 0;
        bool visible = false;
    };

    ScrollbarGeom g_scrollbar;
    bool g_scrollbar_dragging = false;
    int g_scrollbar_grab_dy = 0;

    void clampScrollPosition() {
        const double max_scroll = std::max(0.0, static_cast<double>(g_canvas_height - g_view_height));
        g_scroll_position = std::max(0.0, std::min(g_scroll_position, max_scroll));
        g_scroll_offset = static_cast<int>(g_scroll_position);
    }

    void applyScrollDelta(double delta_px) {
        g_scroll_position -= delta_px;
        clampScrollPosition();
    }

    ScrollbarGeom computeScrollbar(int y_start) {
        ScrollbarGeom sb;
        sb.visible = g_canvas_height > g_view_height;
        if (!sb.visible) return sb;

        sb.track_x0 = g_window_width - kScrollbarW;
        sb.track_x1 = g_window_width;

        const int track_h = g_view_height;
        const int thumb_h = std::max(36, static_cast<int>(
            track_h * (static_cast<double>(g_view_height) / g_canvas_height)));
        const int max_thumb_y = std::max(0, track_h - thumb_h);
        const double max_scroll = static_cast<double>(g_canvas_height - g_view_height);
        const int thumb_y = (max_scroll > 0.0)
            ? static_cast<int>(y_start / max_scroll * max_thumb_y)
            : 0;

        sb.thumb_y0 = thumb_y;
        sb.thumb_y1 = thumb_y + thumb_h;
        g_scrollbar = sb;
        return sb;
    }

    void setScrollFromThumbTop(int thumb_y) {
        const ScrollbarGeom sb = g_scrollbar.visible ? g_scrollbar : computeScrollbar(g_scroll_offset);
        if (!sb.visible) return;

        const int thumb_h = sb.thumb_y1 - sb.thumb_y0;
        const int max_thumb_y = std::max(0, g_view_height - thumb_h);
        thumb_y = std::max(0, std::min(thumb_y, max_thumb_y));

        const double max_scroll = static_cast<double>(g_canvas_height - g_view_height);
        g_scroll_position = (max_thumb_y > 0)
            ? (static_cast<double>(thumb_y) / max_thumb_y) * max_scroll
            : 0.0;
        clampScrollPosition();
    }

    void initReportWindowSize() {
#ifdef _WIN32
        const int sw = GetSystemMetrics(SM_CXSCREEN);
        const int sh = GetSystemMetrics(SM_CYSCREEN);
#else
        const int sw = 1920;
        const int sh = 1080;
#endif
        g_view_height = std::max(520, std::min(sh - 80, 960));
        g_display_width = std::max(800, std::min(g_window_width, sw - 48));
        g_display_height = g_view_height;
    }

    void drawScrollbar(cv::Mat& view, const ScrollbarGeom& sb) {
        if (!sb.visible) return;
        cv::rectangle(view, {sb.track_x0, 0}, {sb.track_x1, g_view_height},
                      cv::Scalar(235, 235, 240), cv::FILLED);
        cv::rectangle(view, {sb.track_x0, 0}, {sb.track_x1, g_view_height},
                      cv::Scalar(200, 200, 210), 1, cv::LINE_AA);
        cv::rectangle(view,
                      {sb.track_x0 + kScrollbarPad, sb.thumb_y0},
                      {sb.track_x1 - kScrollbarPad, sb.thumb_y1},
                      COLOR_ACCENT, cv::FILLED);
        cv::rectangle(view,
                      {sb.track_x0 + kScrollbarPad, sb.thumb_y0},
                      {sb.track_x1 - kScrollbarPad, sb.thumb_y1},
                      cv::Scalar(0, 40, 80), 1, cv::LINE_AA);
    }

    bool pointInRect(int x, int y, int x0, int y0, int x1, int y1) {
        return x >= x0 && x <= x1 && y >= y0 && y <= y1;
    }

    void onMouse(int event, int x, int y, int flags, void* /*userdata*/) {
        const int canvas_y = y + g_scroll_offset;

        if (event == cv::EVENT_LBUTTONDOWN) {
            if (g_save_button.visible &&
                x >= g_save_button.x && x <= g_save_button.x + g_save_button.w &&
                canvas_y >= g_save_button.y && canvas_y <= g_save_button.y + g_save_button.h) {
                g_save_pending = true;
                return;
            }

            if (g_scrollbar.visible) {
                if (pointInRect(x, y, g_scrollbar.track_x0, g_scrollbar.thumb_y0,
                                g_scrollbar.track_x1, g_scrollbar.thumb_y1)) {
                    g_scrollbar_dragging = true;
                    g_scrollbar_grab_dy = y - g_scrollbar.thumb_y0;
                    return;
                }
                if (pointInRect(x, y, g_scrollbar.track_x0, 0,
                                g_scrollbar.track_x1, g_view_height)) {
                    setScrollFromThumbTop(y - (g_scrollbar.thumb_y1 - g_scrollbar.thumb_y0) / 2);
                    return;
                }
            }
        } else if (event == cv::EVENT_LBUTTONUP) {
            g_scrollbar_dragging = false;
        } else if (event == cv::EVENT_MOUSEMOVE && g_scrollbar_dragging) {
            setScrollFromThumbTop(y - g_scrollbar_grab_dy);
        } else if (event == cv::EVENT_MOUSEWHEEL) {
            int delta = cv::getMouseWheelDelta(flags);
            if (delta == 0) {
                // Fallback for some Win32 OpenCV builds.
                delta = (flags >> 16);
            }
            if (delta != 0) {
                applyScrollDelta(static_cast<double>(delta) / 120.0 * SCROLL_SPEED * LINE_HEIGHT);
            }
        }
    }

    bool isArrowUp(int key) {
        return key == 2490368 || key == 65362;
    }

    bool isArrowDown(int key) {
        return key == 2621440 || key == 65364;
    }

    bool isPageUp(int key) {
        return key == 2162688 || key == 65365;
    }

    bool isPageDown(int key) {
        return key == 2228224 || key == 65366;
    }
}

// Open Windows save file dialog
#ifdef _WIN32
std::string openSaveFileDialog() {
    char filename[MAX_PATH] = {0};
    
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFilter = "PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFileTitle = NULL;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = NULL;
    ofn.lpstrTitle = "Save Analysis Report as PDF/PNG";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "png";
    
    if (GetSaveFileNameA(&ofn)) {
        return std::string(filename);
    }
    return "";
}
#endif

AnalysisResults calculateMetrics(const std::vector<MotionSample>& samples,
                                  float scale_um_per_px) {
    AnalysisResults res;
    if (samples.empty()) return res;

    std::vector<float> times, vx, vy, speed, x_pos, y_pos;
    for (const auto& s : samples) {
        times.push_back(s.timestamp_us * 1e-6f);
        vx.push_back(s.vx_um_s);
        vy.push_back(s.vy_um_s);
        speed.push_back(s.speed_um_s);
        x_pos.push_back(s.x_um);
        y_pos.push_back(s.y_um);
    }

    // ==================== STEP 1: Global Statistics (Always Calculated) ====================
    res.max_global_speed = speed.empty() ? 0.0f : *std::max_element(speed.begin(), speed.end());
    res.vx_std = calcStd(vx);
    res.vy_std = calcStd(vy);
    res.speed_std = calcStd(speed);
    
    // Global velocity extremes (always calculated)
    if (!vx.empty()) {
        res.vx_max = *std::max_element(vx.begin(), vx.end());
        res.vx_min = *std::min_element(vx.begin(), vx.end());
    }
    if (!vy.empty()) {
        res.vy_max = *std::max_element(vy.begin(), vy.end());
        res.vy_min = *std::min_element(vy.begin(), vy.end());
    }

    // ==================== STEP 2: Separate Statistics by Speed Range ====================
    // Separate data points into low-speed and high-speed based on peak detection
    // Logic: Once a peak >= 20 um/s is detected, the entire waveform (from rise to fall) is high-speed
    std::vector<float> low_speed_x, low_speed_y, high_speed_x, high_speed_y;
    std::vector<float> low_speed_vx, low_speed_vy, low_speed_speed;
    std::vector<float> high_speed_vx, high_speed_vy, high_speed_speed;
    std::vector<float> low_speed_disp, high_speed_disp;
    const float SPEED_THRESHOLD = 20.0f;
    const float WAVE_END_THRESHOLD = 0.5f;  // Threshold to consider wave ended (um/s)
    
    // Step 1: Find all high-speed peaks and their wave intervals
    auto high_peaks_for_intervals = findPeaks(speed, times, SPEED_THRESHOLD, true);
    std::vector<std::pair<int, int>> high_speed_intervals;  // (start_idx, end_idx)
    
    for (const auto& peak : high_peaks_for_intervals) {
        // Find wave start: go backward until speed drops below WAVE_END_THRESHOLD
        int wave_start = peak.index;
        for (int i = peak.index; i >= 0; --i) {
            if (speed[i] < WAVE_END_THRESHOLD) {
                wave_start = i;
                break;
            }
            wave_start = i;
        }
        
        // Find wave end: go forward until speed drops below WAVE_END_THRESHOLD
        int wave_end = peak.index;
        for (int i = peak.index; i < static_cast<int>(speed.size()); ++i) {
            if (speed[i] < WAVE_END_THRESHOLD) {
                wave_end = i;
                break;
            }
            wave_end = i;
        }
        
        high_speed_intervals.push_back({wave_start, wave_end});
    }
    
    // Step 2: Merge overlapping intervals
    std::vector<std::pair<int, int>> merged_intervals;
    if (!high_speed_intervals.empty()) {
        std::sort(high_speed_intervals.begin(), high_speed_intervals.end());
        merged_intervals.push_back(high_speed_intervals[0]);
        
        for (size_t i = 1; i < high_speed_intervals.size(); ++i) {
            auto& last = merged_intervals.back();
            const auto& current = high_speed_intervals[i];
            
            if (current.first <= last.second) {  // Overlapping or adjacent
                last.second = std::max(last.second, current.second);  // Merge
            } else {
                merged_intervals.push_back(current);
            }
        }
    }
    
    // Step 3: Classify each point based on merged intervals
    std::vector<bool> is_high_speed(speed.size(), false);
    for (const auto& interval : merged_intervals) {
        for (int i = interval.first; i <= interval.second && i < static_cast<int>(speed.size()); ++i) {
            is_high_speed[i] = true;
        }
    }
    
    // Step 4: Separate data
    for (size_t i = 0; i < speed.size(); ++i) {
        if (is_high_speed[i]) {
            // High-speed segment (entire waveform with peak >= 20)
            high_speed_x.push_back(x_pos[i]);
            high_speed_y.push_back(y_pos[i]);
            high_speed_vx.push_back(vx[i]);
            high_speed_vy.push_back(vy[i]);
            high_speed_speed.push_back(speed[i]);
        } else {
            // Low-speed segment
            low_speed_x.push_back(x_pos[i]);
            low_speed_y.push_back(y_pos[i]);
            low_speed_vx.push_back(vx[i]);
            low_speed_vy.push_back(vy[i]);
            low_speed_speed.push_back(speed[i]);
        }
    }
    
    // Global displacement range (from all data)
    res.x_max_um = *std::max_element(x_pos.begin(), x_pos.end());
    res.x_min_um = *std::min_element(x_pos.begin(), x_pos.end());
    res.y_max_um = *std::max_element(y_pos.begin(), y_pos.end());
    res.y_min_um = *std::min_element(y_pos.begin(), y_pos.end());

    // Total displacement magnitude range (global)
    std::vector<float> total_disp;
    for (size_t i = 0; i < x_pos.size(); ++i) {
        float dx = x_pos[i] - x_pos.front();
        float dy = y_pos[i] - y_pos.front();
        total_disp.push_back(std::sqrt(dx*dx + dy*dy));
    }
    res.total_disp_max_um = *std::max_element(total_disp.begin(), total_disp.end());
    res.total_disp_min_um = *std::min_element(total_disp.begin(), total_disp.end());
    
    // Low-speed displacement range (speed < 20 um/s)
    if (!low_speed_x.empty()) {
        res.low_speed_x_max_um = *std::max_element(low_speed_x.begin(), low_speed_x.end());
        res.low_speed_x_min_um = *std::min_element(low_speed_x.begin(), low_speed_x.end());
        res.low_speed_y_max_um = *std::max_element(low_speed_y.begin(), low_speed_y.end());
        res.low_speed_y_min_um = *std::min_element(low_speed_y.begin(), low_speed_y.end());
        
        // Low-speed total displacement (from low-speed starting point)
        float low_start_x = low_speed_x.front();
        float low_start_y = low_speed_y.front();
        for (size_t i = 0; i < low_speed_x.size(); ++i) {
            float dx = low_speed_x[i] - low_start_x;
            float dy = low_speed_y[i] - low_start_y;
            low_speed_disp.push_back(std::sqrt(dx*dx + dy*dy));
        }
        res.low_speed_total_disp_max_um = *std::max_element(low_speed_disp.begin(), low_speed_disp.end());
        res.low_speed_total_disp_min_um = *std::min_element(low_speed_disp.begin(), low_speed_disp.end());
        
        // Low-speed velocity range
        res.low_speed_vx_max = *std::max_element(low_speed_vx.begin(), low_speed_vx.end());
        res.low_speed_vx_min = *std::min_element(low_speed_vx.begin(), low_speed_vx.end());
        res.low_speed_vy_max = *std::max_element(low_speed_vy.begin(), low_speed_vy.end());
        res.low_speed_vy_min = *std::min_element(low_speed_vy.begin(), low_speed_vy.end());
        res.low_speed_max = *std::max_element(low_speed_speed.begin(), low_speed_speed.end());
        res.low_speed_min = *std::min_element(low_speed_speed.begin(), low_speed_speed.end());
        
        res.has_stable_motion = true;
    }
    
    // High-speed displacement range (speed >= 20 um/s)
    if (!high_speed_x.empty()) {
        res.high_speed_x_max_um = *std::max_element(high_speed_x.begin(), high_speed_x.end());
        res.high_speed_x_min_um = *std::min_element(high_speed_x.begin(), high_speed_x.end());
        res.high_speed_y_max_um = *std::max_element(high_speed_y.begin(), high_speed_y.end());
        res.high_speed_y_min_um = *std::min_element(high_speed_y.begin(), high_speed_y.end());
        
        // High-speed total displacement (from high-speed starting point)
        float high_start_x = high_speed_x.front();
        float high_start_y = high_speed_y.front();
        for (size_t i = 0; i < high_speed_x.size(); ++i) {
            float dx = high_speed_x[i] - high_start_x;
            float dy = high_speed_y[i] - high_start_y;
            high_speed_disp.push_back(std::sqrt(dx*dx + dy*dy));
        }
        res.high_speed_total_disp_max_um = *std::max_element(high_speed_disp.begin(), high_speed_disp.end());
        res.high_speed_total_disp_min_um = *std::min_element(high_speed_disp.begin(), high_speed_disp.end());
    }

    // ==================== STEP 3: Frequency Analysis (from low-speed peaks < 20 um/s) ====================
    // Find all peaks, then filter for low-speed ones
    auto all_peaks = findPeaks(speed, times, 5.0f, true);
    std::vector<Peak> low_speed_peaks;
    for (const auto& p : all_peaks) {
        if (p.value < 20.0f) {
            low_speed_peaks.push_back(p);
        }
    }
    res.low_speed_peak_count = static_cast<int>(low_speed_peaks.size());

    if (low_speed_peaks.size() >= 2) {
        res.has_stable_motion = true;
        std::vector<float> intervals;
        for (size_t i = 1; i < low_speed_peaks.size(); ++i) {
            intervals.push_back(low_speed_peaks[i].time_s - low_speed_peaks[i-1].time_s);
        }
        if (!intervals.empty()) {
            float max_interval = *std::max_element(intervals.begin(), intervals.end());
            float min_interval = *std::min_element(intervals.begin(), intervals.end());
            res.min_frequency_hz = 1.0f / max_interval;
            res.max_frequency_hz = 1.0f / min_interval;

            float avg_interval = std::accumulate(intervals.begin(), intervals.end(), 0.0f) / intervals.size();
            res.dominant_frequency_hz = 1.0f / avg_interval;
        }
    }

    // ==================== STEP 4: Start-Stop Motion Parameters (if high-speed peaks exist) ====================
    // Find high-speed peaks (>= 20 um/s threshold)
    float high_threshold = 20.0f;
    auto raw_high_peaks = findPeaks(speed, times, high_threshold, true);
    
    // Merge peaks that are too close (within 0.5 seconds) to avoid double-counting
    auto high_peaks = mergeClosePeaks(raw_high_peaks, 0.5f);
    
    res.peak_count = static_cast<int>(high_peaks.size());
    res.has_start_stop_motion = (res.peak_count > 0);

    // Debug output
    std::cout << "[DEBUG] Found " << raw_high_peaks.size() << " raw high-speed peaks, "
              << res.peak_count << " after merging (>= " << high_threshold << " um/s)\n";
    for (const auto& p : high_peaks) {
        std::cout << "[DEBUG]   Peak at t=" << p.time_s << "s, speed=" << p.value 
                  << " um/s, vy=" << vy[p.index] << " um/s\n";
    }

    if (res.has_start_stop_motion) {
        // Find max speed among high peaks
        res.max_speed = high_peaks.front().value;
        for (const auto& p : high_peaks) {
            if (p.value > res.max_speed) res.max_speed = p.value;
        }

        // Calculate per-peak parameters
        float total_x_disp = 0.0f;
        float total_disp = 0.0f;
        
        // vy direction analysis accumulators
        float total_rise_time = 0.0f;
        float total_fall_time = 0.0f;
        float total_rise_y_disp = 0.0f;
        float total_fall_y_disp = 0.0f;
        
        // Track individual peak Y displacements for min/max calculation
        std::vector<float> rise_y_disps, fall_y_disps;
        
        int valid_peaks = 0;
        res.rise_peak_count = 0;
        res.fall_peak_count = 0;

        for (const auto& peak : high_peaks) {
            // vy direction analysis: determine if this is rising or falling motion
            // Check vy at the peak moment to determine direction (do this for ALL peaks)
            float vy_at_peak = vy[peak.index];
            bool is_rising = (vy_at_peak >= 0);
            if (is_rising) {
                res.rise_peak_count++;
            } else {
                res.fall_peak_count++;
            }
            std::cout << "[DEBUG]   Peak t=" << peak.time_s << "s: vy=" << vy_at_peak 
                      << " -> " << (is_rising ? "RISING" : "FALLING") 
                      << " (rise=" << res.rise_peak_count << ", fall=" << res.fall_peak_count << ")\n";

            // Rise/Fall time (10%-90%)
            float transition_time = calcRiseTime(speed, times, peak.index);
            if (is_rising) {
                total_rise_time += transition_time;
            } else {
                total_fall_time += transition_time;
            }

            // Calculate displacement for this peak using simple window method
            // Use a fixed window around the peak to ensure we always get displacement
            int window_start = std::max(0, peak.index - 10);
            int window_end = std::min(static_cast<int>(speed.size()) - 1, peak.index + 10);
            
            // Alternative: use 50% of peak speed as boundary
            int speed_based_start = peak.index;
            int speed_based_end = peak.index;
            float half_peak_speed = peak.value * 0.5f;
            
            // Search backward for 50% speed point
            for (int i = peak.index; i >= 0; --i) {
                speed_based_start = i;
                if (speed[i] < half_peak_speed) break;
            }
            // Search forward for 50% speed point
            for (int i = peak.index; i < static_cast<int>(speed.size()); ++i) {
                speed_based_end = i;
                if (speed[i] < half_peak_speed) break;
            }
            
            // Use the larger window to capture full motion
            int disp_start = std::min(window_start, speed_based_start);
            int disp_end = std::max(window_end, speed_based_end);
            
            if (disp_end > disp_start) {
                float peak_x_disp = std::abs(x_pos[disp_end] - x_pos[disp_start]);
                float peak_y_disp = y_pos[disp_end] - y_pos[disp_start]; // signed Y displacement
                float peak_total_disp = std::sqrt(peak_x_disp*peak_x_disp + peak_y_disp*peak_y_disp);

                total_x_disp += peak_x_disp;
                total_disp += peak_total_disp;
                
                // Accumulate displacement by direction (for ALL peaks that have valid range)
                float abs_y_disp = std::abs(peak_y_disp);
                if (is_rising) {
                    total_rise_y_disp += abs_y_disp;
                    rise_y_disps.push_back(abs_y_disp);  // Track for min/max
                } else {
                    total_fall_y_disp += abs_y_disp;
                    fall_y_disps.push_back(abs_y_disp);  // Track for min/max
                }
                
                valid_peaks++;
            } else {
                // Fallback: use simple peak-to-peak displacement from peak index to next/prev sample
                // This ensures we always have some displacement for direction analysis
                if (peak.index > 0 && peak.index < static_cast<int>(speed.size()) - 1) {
                    float fallback_y_disp = std::abs(y_pos[peak.index + 1] - y_pos[peak.index - 1]);
                    if (is_rising) {
                        total_rise_y_disp += fallback_y_disp;
                    } else {
                        total_fall_y_disp += fallback_y_disp;
                    }
                    // Note: valid_peaks not incremented for fallback to keep avg Peak X Disp accurate
                }
            }
        }

        // Average per-peak displacements
        if (valid_peaks > 0) {
            res.avg_peak_x_displacement_um = total_x_disp / valid_peaks;
            res.avg_peak_total_displacement_um = total_disp / valid_peaks;
        }
        // vy direction-specific results
        if (res.rise_peak_count > 0) {
            res.avg_rise_y_displacement_um = total_rise_y_disp / res.rise_peak_count;
            res.avg_rise_time_ms = total_rise_time / res.rise_peak_count;
        }
        if (res.fall_peak_count > 0) {
            res.avg_fall_y_displacement_um = total_fall_y_disp / res.fall_peak_count;
            res.avg_fall_time_ms = total_fall_time / res.fall_peak_count;
        }
        
        // Calculate min/max Y displacement for rising (upward) peaks
        if (!rise_y_disps.empty()) {
            res.y_up_disp_max_um = *std::max_element(rise_y_disps.begin(), rise_y_disps.end());
            res.y_up_disp_min_um = *std::min_element(rise_y_disps.begin(), rise_y_disps.end());
        }
        // Calculate min/max Y displacement for falling (downward) peaks
        if (!fall_y_disps.empty()) {
            res.y_down_disp_max_um = *std::max_element(fall_y_disps.begin(), fall_y_disps.end());
            res.y_down_disp_min_um = *std::min_element(fall_y_disps.begin(), fall_y_disps.end());
        }
        
        // Debug output final stats
        std::cout << "[DEBUG] Final: rise_peaks=" << res.rise_peak_count 
                  << ", fall_peaks=" << res.fall_peak_count
                  << ", rise_disp=" << res.avg_rise_y_displacement_um
                  << ", fall_disp=" << res.avg_fall_y_displacement_um << "\n";
    }

    // ==================== STEP 5: Acceleration (Only for high-speed motion v >= 20 um/s) ====================
    // Calculate acceleration only when start-stop motion is detected
    if (res.has_start_stop_motion) {
        std::vector<float> ax, ay;
        for (size_t i = 1; i < times.size(); ++i) {
            float dt = times[i] - times[i-1];
            if (dt > 1e-6f) {
                ax.push_back((vx[i] - vx[i-1]) / dt);
                ay.push_back((vy[i] - vy[i-1]) / dt);
            }
        }
        if (!ax.empty()) {
            res.max_ax = *std::max_element(ax.begin(), ax.end());
            res.min_ax = *std::min_element(ax.begin(), ax.end());
        }
        if (!ay.empty()) {
            res.max_ay = *std::max_element(ay.begin(), ay.end());
            res.min_ay = *std::min_element(ay.begin(), ay.end());
        }
    }

    // ==================== STEP 6: Common Parameters (Always Calculated) ====================
    // Equivalent stiffness: k = m * a / x (only if acceleration was calculated)
    float m_eff = 0.1f;
    float total_disp_range = res.has_start_stop_motion ?
        res.avg_peak_total_displacement_um :
        (res.total_disp_max_um - res.total_disp_min_um);

    if (total_disp_range > 1e-6f && res.has_start_stop_motion) {
        float max_a = std::sqrt(res.max_ax * res.max_ax + res.max_ay * res.max_ay);
        res.equiv_stiffness_n_m = m_eff * max_a * 1e-6f / (total_disp_range * 1e-6f);
    }

    // Damping ratio from logarithmic decrement using ALL peaks (both high and low speed)
    // Combine all peaks for better damping estimation
    std::vector<Peak> all_damping_peaks = all_peaks; // Use all detected peaks
    
    if (all_damping_peaks.size() >= 2) {
        // Method: average logarithmic decrement across all consecutive peak pairs
        float total_delta = 0.0f;
        int valid_pairs = 0;
        
        for (size_t i = 1; i < all_damping_peaks.size(); ++i) {
            float A_prev = all_damping_peaks[i-1].value;
            float A_curr = all_damping_peaks[i].value;
            // Accept pairs where amplitude decreases (typical damped oscillation)
            if (A_curr > 1e-6f && A_prev > A_curr) {
                total_delta += std::log(A_prev / A_curr);
                valid_pairs++;
            }
        }
        
        if (valid_pairs > 0) {
            float avg_delta = total_delta / valid_pairs;
            // Damping ratio from logarithmic decrement: zeta = delta / sqrt(4*pi^2 + delta^2)
            res.equiv_damping_ratio = avg_delta / std::sqrt(4.0f * 3.14159f * 3.14159f + avg_delta * avg_delta);
        }
    }

    return res;
}

// Calculate required canvas height - must match actual drawing exactly
int calculateCanvasHeight(const std::vector<MotionSample>& samples,
                          const AnalysisResults& res) {
    int y = 40;  // Initial offset
    
    // drawPaperHeader:
    // y += 40 (title) + 28 (subtitle) + 18 (line offset) + 3 (line itself)
    // + SECTION_SPACING (45)
    y += 40 + 28 + 18 + 45;
    
    // drawAbstract:
    // y += 12 (line gap) + 30 (summary text)
    // + SECTION_SPACING (45)
    y += 12 + 30 + 45;
    
    // drawMethodology:
    // max column height = 24 + 4*20 = 104, but uses max(y, start_y+110)
    // + SECTION_SPACING (45)
    y += 110 + 45;
    
    // drawResultsSection:
    // y += 12 (line gap) 
    // + SECTION_SPACING (45)
    y += 12 + 45;
    
    // drawTrajectoryFigure:
    // y += 30 (title) + kTrajH (560) + 10 (gap)
    // caption written, then + SECTION_SPACING (45)
    y += 30 + 560 + 10 + 45;
    
    // drawVelocityFigures: 3 taller subplots (220 height)
    // title(35) + plot1(220+25) + plot2(220+25) + plot3(220) + caption(25) + spacing(45)
    y += 35 + 220 + 25 + 220 + 25 + 220 + 25 + 45;

    // drawAccelerationFigures: same layout as velocity
    // title(35) + plot1(220+25) + plot2(220+25) + plot3(220) + caption(25) + spacing(45)
    y += 35 + 220 + 25 + 220 + 25 + 220 + 25 + 45;

    // drawDataTable: 3 tables
    // Table 1: 30 + 28 + 15*28 + 15 = ~505 (15 rows: +3 velocity range rows)
    // Table 2: 20 + 30 + 28 + 19*28 + 15 = ~647 (19 rows: +4 Y direction displacement min/max)
    // Table 3: 20 + 30 + 28 + 2*28 + 20 = ~180
    // Spacing: 45
    y += 505 + 647 + 180 + 45;
    
    // Footer (after drawDataTable's SECTION_SPACING, the y is already incremented)
    // Just need space for: 25 (gap) + 20 (line to text) + some padding
    y += 25 + 20 + 60;
    
    // Add extra margin to ensure everything is visible
    y += 100;
    
    return y;
}

void drawFullCanvas(cv::Mat& canvas,
                    const std::vector<MotionSample>& samples,
                    const AnalysisResults& res) {
    canvas.setTo(COLOR_BG);
    
    std::vector<float> times, vx, vy, speed, x_pos, y_pos;
    for (const auto& s : samples) {
        times.push_back(s.timestamp_us * 1e-6f);
        vx.push_back(s.vx_um_s);
        vy.push_back(s.vy_um_s);
        speed.push_back(s.speed_um_s);
        x_pos.push_back(s.x_um);
        y_pos.push_back(s.y_um);
    }
    
    int y = 40;
    
    // Paper-style header
    drawPaperHeader(canvas, y, times.empty() ? 0 : times.back() - times.front(), samples.size());
    
    // Abstract section
    drawAbstract(canvas, y, res);
    
    // Methodology section
    drawMethodology(canvas, y);
    
    // Results section header
    drawResultsSection(canvas, y, samples, times, vx, vy, speed, res);
    
    // Figure 1: Trajectory
    drawTrajectoryFigure(canvas, y, samples);
    
    // Figure 2: Velocity dynamics
    drawVelocityFigures(canvas, y, samples, times, vx, vy, speed, res);

    // Figure 3: Acceleration dynamics
    drawAccelerationFigures(canvas, y, samples, times, vx, vy, speed);

    // Table 1: Data summary
    drawDataTable(canvas, y, res);
    
    // Footer with controls
    y += 25;
    cv::line(canvas, {MARGIN_LEFT, y}, {g_window_width - MARGIN_RIGHT, y}, COLOR_ACCENT, 2);
    y += 20;
    cv::putText(canvas, "[S] Save PNG  [P] Export Data  [Wheel/Drag Bar] Scroll  [ESC] Exit",
               {MARGIN_LEFT, y}, kFontBold, 0.45, COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
}

bool runPostAnalysis(const std::vector<MotionSample>& samples,
                     float scale_um_per_px,
                     const std::string& out_dir) {
    if (samples.empty()) {
        std::cerr << "No data available for analysis.\n";
        return false;
    }
    
    std::cout << "\nGenerating academic analysis report...\n";
    
    g_scroll_position = 0.0;
    g_scroll_offset = 0;
    g_scrollbar_dragging = false;
    g_save_pending = false;
    initReportWindowSize();

    AnalysisResults res = calculateMetrics(samples, scale_um_per_px);
    
    // Calculate required canvas height first
    int required_height = calculateCanvasHeight(samples, res);
    g_canvas_height = required_height;
    
    // Create canvas with exact required height
    cv::Mat full_canvas(g_canvas_height, g_window_width, CV_8UC3);
    drawFullCanvas(full_canvas, samples, res);
    
    cv::Mat view(g_view_height, g_window_width, CV_8UC3);
    
    const char* kWindowName = "Academic Analysis Report";
    cv::namedWindow(kWindowName, cv::WINDOW_NORMAL);
    cv::resizeWindow(kWindowName, g_display_width, g_display_height);
    cv::moveWindow(kWindowName, 24, 24);
    cv::setMouseCallback(kWindowName, onMouse, nullptr);
    
    std::cout << "Academic report generated. Controls:\n";
    std::cout << "  [Save as PDF] Button (top-right) = Save to custom location\n";
    std::cout << "  Mouse Wheel / Drag Scrollbar / Up-Down / PgUp-PgDn = Scroll\n";
    std::cout << "  S = Quick export report (PNG to results folder)\n";
    std::cout << "  P = Export numerical data (TXT)\n";
    std::cout << "  ESC/Q = Exit\n";
    
    bool save_img = false;
    bool running = true;
    
    while (running) {
        // Check if save button was clicked
        if (g_save_pending) {
            g_save_pending = false;
#ifdef _WIN32
            std::string save_path = openSaveFileDialog();
            if (!save_path.empty()) {
                cv::imwrite(save_path, full_canvas);
                std::cout << "Report saved to: " << save_path << "\n";
                save_img = true;
                
                // Show success message on canvas
                cv::Mat temp_canvas;
                full_canvas.copyTo(temp_canvas);
                cv::rectangle(temp_canvas, {g_window_width/2 - 150, 30}, {g_window_width/2 + 150, 70}, 
                             cv::Scalar(200, 255, 200), cv::FILLED);
                cv::rectangle(temp_canvas, {g_window_width/2 - 150, 30}, {g_window_width/2 + 150, 70}, 
                             cv::Scalar(0, 150, 0), 2);
                cv::putText(temp_canvas, "Saved successfully!", {g_window_width/2 - 80, 60}, 
                           kFontBold, 0.6, cv::Scalar(0, 100, 0), 1, cv::LINE_AA);
                temp_canvas.copyTo(full_canvas);
                
                // Redraw after 1.5 seconds
                cv::imshow(kWindowName, view);
                cv::waitKey(1500);
                drawFullCanvas(full_canvas, samples, res);
            }
#endif
        }
        
        clampScrollPosition();
        const int y_start = g_scroll_offset;
        
        view.setTo(COLOR_BG);
        const int copy_h = std::min(g_view_height, g_canvas_height - y_start);
        if (copy_h > 0) {
            full_canvas(cv::Rect(0, y_start, g_window_width, copy_h))
                .copyTo(view(cv::Rect(0, 0, g_window_width, copy_h)));
        }

        const ScrollbarGeom sb = computeScrollbar(y_start);
        drawScrollbar(view, sb);

        // Scroll position hint (bottom-left of viewport)
        if (sb.visible) {
            std::ostringstream scroll_hint;
            scroll_hint << (y_start * 100 / std::max(1, g_canvas_height - g_view_height)) << "%";
            cv::putText(view, scroll_hint.str(), {8, g_view_height - 10}, kFont, 0.42,
                        COLOR_TEXT_SECONDARY, 1, cv::LINE_AA);
        }
        
        cv::imshow(kWindowName, view);
        
        const int key = cv::waitKeyEx(30);
        
        if (key == 27 || key == 'q' || key == 'Q') {
            running = false;
        } else if (key == 's' || key == 'S') {
            std::string img_path = out_dir + "/academic_analysis_report.png";
            cv::imwrite(img_path, full_canvas);
            std::cout << "Academic report exported to: " << img_path << "\n";
            save_img = true;
        } else if (key == 'p' || key == 'P') {
            std::string txt_path = out_dir + "/analysis_data.txt";
            {
                std::ofstream f(txt_path);
                f << "EVENT-BASED MOTION TRACKING - NUMERICAL ANALYSIS\n";
                f << "=================================================\n\n";
                f << "Generated: " << getCurrentTimestamp() << "\n";
                f << "Global Max Speed: " << res.max_global_speed << " um/s\n";
                f << "Has Stable Motion: " << (res.has_stable_motion ? "Yes" : "No") << "\n";
                f << "Has Start-Stop Motion: " << (res.has_start_stop_motion ? "Yes" : "No") << "\n\n";
                
                // Table 1: Low-Speed Motion Parameters
                f << "TABLE 1: LOW-SPEED MOTION PARAMETERS (speed < 20 um/s)\n";
                f << "-------------------------------------------------------------------\n";
                if (res.has_stable_motion) {
                    f << "  X Displacement Range (<10 um/s): " << res.low_speed_x_min_um << " ~ " << res.low_speed_x_max_um << " um\n";
                    f << "  Y Displacement Range (<10 um/s): " << res.low_speed_y_min_um << " ~ " << res.low_speed_y_max_um << " um\n";
                    f << "  Total Displacement Range (<10 um/s): " << res.low_speed_total_disp_min_um << " ~ " << res.low_speed_total_disp_max_um << " um\n";
                    f << "  Vx Range (<10 um/s): " << res.low_speed_vx_min << " ~ " << res.low_speed_vx_max << " um/s\n";
                    f << "  Vy Range (<10 um/s): " << res.low_speed_vy_min << " ~ " << res.low_speed_vy_max << " um/s\n";
                    f << "  Speed Range (<10 um/s): " << res.low_speed_min << " ~ " << res.low_speed_max << " um/s\n";
                } else {
                    f << "  X/Y/Total Displacement: N/A (no low-speed data)\n";
                    f << "  Vx/Vy/Speed Range: N/A (no low-speed data)\n";
                }
                f << "  Speed Std Dev (global): " << res.speed_std << " um/s\n";
                f << "  Vx Std Dev (global): " << res.vx_std << " um/s\n";
                f << "  Vy Std Dev (global): " << res.vy_std << " um/s\n";
                f << "  Low-Speed Peak Count: " << res.low_speed_peak_count << "\n";
                if (res.low_speed_peak_count >= 2) {
                    f << "  Dominant Frequency: " << res.dominant_frequency_hz << " Hz\n";
                    f << "  Frequency Range: " << res.min_frequency_hz << " ~ " << res.max_frequency_hz << " Hz\n";
                } else {
                    f << "  Dominant Frequency: N/A (need >= 2 peaks)\n";
                }
                f << "\n";
                
                // Table 2: High-Speed Motion Parameters
                f << "TABLE 2: HIGH-SPEED MOTION PARAMETERS (speed >= 20 um/s)\n";
                f << "-------------------------------------------------------------------\n";
                if (res.has_start_stop_motion) {
                    f << "  X Displacement Range (>=10 um/s): " << res.high_speed_x_min_um << " ~ " << res.high_speed_x_max_um << " um\n";
                    f << "  Y Displacement Range (>=10 um/s): " << res.high_speed_y_min_um << " ~ " << res.high_speed_y_max_um << " um\n";
                    f << "  Total Displacement Range (>=10 um/s): " << res.high_speed_total_disp_min_um << " ~ " << res.high_speed_total_disp_max_um << " um\n";
                    f << "  High-Speed Peak Count: " << res.peak_count << "\n";
                    f << "  Max Peak Speed: " << res.max_speed << " um/s\n";
                    f << "  Avg Peak X Displacement: " << res.avg_peak_x_displacement_um << " um\n";
                    f << "  Avg Peak Total Displacement: " << res.avg_peak_total_displacement_um << " um\n";
                    f << "\n  --- vy Direction Analysis (Positive=Upward, Negative=Downward) ---\n";
                    f << "  Rising Peaks (vy>0): " << res.rise_peak_count << "\n";
                    if (res.rise_peak_count > 0) {
                        f << "    Avg Rise Time: " << res.avg_rise_time_ms << " ms\n";
                        f << "    Avg Y Disp. Upward: " << res.avg_rise_y_displacement_um << " um\n";
                        f << "    Y Up Disp. Max/Min: " << res.y_up_disp_max_um << " / " << res.y_up_disp_min_um << " um\n";
                    }
                    f << "  Falling Peaks (vy<0): " << res.fall_peak_count << "\n";
                    if (res.fall_peak_count > 0) {
                        f << "    Avg Fall Time: " << res.avg_fall_time_ms << " ms\n";
                        f << "    Avg Y Disp. Downward: " << res.avg_fall_y_displacement_um << " um\n";
                        f << "    Y Down Disp. Max/Min: " << res.y_down_disp_max_um << " / " << res.y_down_disp_min_um << " um\n";
                    }
                    f << "\n  --- Acceleration (calculated for high-speed motion only) ---\n";
                    f << "  Ax Acceleration (max/min): " << res.max_ax << " / " << res.min_ax << " um/s^2\n";
                    f << "  Ay Acceleration (max/min): " << res.max_ay << " / " << res.min_ay << " um/s^2\n";
                } else {
                    f << "  X/Y/Total Displacement Range (>=20 um/s): N/A (no high-speed data)\n";
                    f << "  High-Speed Peak Count: 0\n";
                    f << "  No high-speed peaks detected (all speeds < 20 um/s)\n";
                    f << "  Acceleration: N/A (only calculated for high-speed motion v >= 20 um/s)\n";
                }
                f << "\n";
                
                // Table 3: Common Parameters
                f << "TABLE 3: COMMON MECHANICAL PARAMETERS\n";
                f << "-------------------------------------------------------------------\n";
                f << "  Equivalent Stiffness: " << res.equiv_stiffness_n_m << " N/m\n";
                f << "  Damping Ratio: " << res.equiv_damping_ratio << "\n";
                f << "\n  --- Global Velocity Extremes (all data) ---\n";
                f << "  Vx Max: " << res.vx_max << " um/s\n";
                f << "  Vx Min: " << res.vx_min << " um/s\n";
                f << "  Vy Max: " << res.vy_max << " um/s\n";
                f << "  Vy Min: " << res.vy_min << " um/s\n";
            }
            std::cout << "Numerical data exported to: " << txt_path << "\n";
            save_img = true;
        } else if (isArrowUp(key)) {
            applyScrollDelta(LINE_HEIGHT);
        } else if (isArrowDown(key)) {
            applyScrollDelta(-LINE_HEIGHT);
        } else if (isPageUp(key)) {
            applyScrollDelta(g_view_height * 0.85);
        } else if (isPageDown(key)) {
            applyScrollDelta(-g_view_height * 0.85);
        }
    }
    
    cv::destroyWindow(kWindowName);
    return save_img;
}

void saveAnalysisToPDF(const std::vector<MotionSample>& samples,
                       const AnalysisResults& results,
                       const std::string& filepath) {
    std::string png_path = filepath.substr(0, filepath.find_last_of('.')) + ".png";
    
    cv::Mat full_canvas(g_canvas_height, g_window_width, CV_8UC3);
    drawFullCanvas(full_canvas, samples, results);
    cv::imwrite(png_path, full_canvas);
    
    std::cout << "Academic analysis report saved to: " << png_path << "\n";
}

} // namespace evt
