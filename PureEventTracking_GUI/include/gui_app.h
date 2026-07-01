#pragma once
#include "app_params.h"
#include "gl_texture.h"
#include "motion_analyzer.h"
#include "plot_renderer.h"
#include "sdk_wrapper.h"

#include "imgui.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include <opencv2/core.hpp>

struct PanelLayout {
    int event_w = 640, event_h = 360;
    int traj_w = 640, traj_h = 360;
    int speed_w = 720, speed_h = 280;
    int vx_w = 720, vx_h = 240;
    int vy_w = 720, vy_h = 240;
};

enum class SessionState {
    Idle,
    Running,
    Stopped
};

class PureEventGUIApp {
public:
    PureEventGUIApp() = default;
    ~PureEventGUIApp() { shutdown(); }

    bool initialize(int width, int height);
    void run();
    void shutdown();

private:
    HWND hwnd_ = nullptr;
    HDC hdc_ = nullptr;
    HGLRC hglrc_ = nullptr;
    int window_width_ = 1280;
    int window_height_ = 720;
    ImGuiIO* io_ = nullptr;
    bool imgui_initialized_ = false;

    pet::AppParams params_;
    pet::CameraParams pending_camera_params_;
    SessionState session_state_ = SessionState::Idle;
    std::string status_message_ = "就绪 - 点击「开始」连接相机";

    std::unique_ptr<dvs::DvsCameraDriver> camera_;
    std::unique_ptr<evt::MotionAnalyzer> analyzer_;
    std::unique_ptr<viz::PlotRenderer> plot_renderer_;

    GLTexture tex_event_frame_;
    GLTexture tex_trajectory_;
    GLTexture tex_speed_;
    GLTexture tex_vx_;
    GLTexture tex_vy_;

    cv::Mat mat_event_;
    cv::Mat mat_traj_;
    cv::Mat mat_speed_;
    cv::Mat mat_vx_;
    cv::Mat mat_vy_;

    std::vector<evt::MotionSample> samples_;
    evt::AnalyzerStatus analyzer_status_;

    bool recording_ = false;
    std::chrono::steady_clock::time_point session_start_;
    std::chrono::steady_clock::time_point last_process_;
    std::chrono::steady_clock::time_point last_chart_update_;
    std::chrono::steady_clock::time_point last_fps_tick_;
    int ui_frame_count_ = 0;
    float ui_fps_ = 0.0f;

    bool camera_params_dirty_ = false;
    PanelLayout panel_layout_;
    PanelLayout last_drawn_layout_{};

    PanelLayout computePanelLayout(float display_w, float display_h) const;
    void refreshPanelLayout();
    static void ensureMat(cv::Mat& mat, int w, int h);

    void renderUI();
    void renderMenuBar();
    void renderToolbar();
    void renderParamsSidebar();
    void renderMainDisplay();
    void renderLiveBar();
    void renderStatusBar();

    void onStart();
    void onStop();
    void onToggleRecord();
    void onExport();
    void applyHotParams();
    void updateTextures();
    void updateCharts();
    void pollLiveProcessing();
    viz::ChartViewConfig chartViewConfig() const;

    static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};
