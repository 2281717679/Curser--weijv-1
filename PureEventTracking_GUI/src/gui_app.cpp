#include "gui_app.h"
#include "post_analysis.h"

#include "imgui_impl_win32.h"
#include "imgui_impl_opengl2.h"

#include <windows.h>
#include <GL/gl.h>
#include <commdlg.h>

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <thread>

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

void loadChineseFont(ImGuiIO& io) {
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.FontNo = 0;  // msyh.ttc 为字体集合，需指定索引

    const char* font_paths[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/msyhbd.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
    };

    ImFont* font = nullptr;
    for (const char* path : font_paths) {
        if (std::filesystem::exists(path)) {
            font = io.Fonts->AddFontFromFileTTF(
                path, 18.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
            break;
        }
    }

    if (!font) {
        io.Fonts->AddFontDefault();
        return;
    }

    // 显式设为默认字体（必须在中文字体加载后设置，不能先 AddFontDefault）
    io.FontDefault = font;
}

std::string formatElapsed(std::chrono::steady_clock::time_point start) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    const int total_s = static_cast<int>(ms / 1000);
    const int h = total_s / 3600;
    const int m = (total_s % 3600) / 60;
    const int s = total_s % 60;
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << h << ':'
        << std::setw(2) << m << ':' << std::setw(2) << s;
    return oss.str();
}

} // namespace

LRESULT WINAPI PureEventGUIApp::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED && ImGui::GetCurrentContext()) {
            RECT rect;
            GetClientRect(hWnd, &rect);
            ImGui::GetIO().DisplaySize = ImVec2(
                static_cast<float>(rect.right - rect.left),
                static_cast<float>(rect.bottom - rect.top));
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

bool PureEventGUIApp::initialize(int width, int height) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = L"PureEventTrackGUI";
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowW(wc.lpszClassName, L"\u7eaf\u4e8b\u4ef6\u8ddf\u8e2a - KLT \u8fd0\u52a8\u5206\u6790",
                          WS_OVERLAPPEDWINDOW, 100, 100, width, height,
                          nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd_) return false;

    hdc_ = GetDC(hwnd_);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.iLayerType = PFD_MAIN_PLANE;

    int pixel_format = ChoosePixelFormat(hdc_, &pfd);
    if (!pixel_format || !SetPixelFormat(hdc_, pixel_format, &pfd)) return false;

    hglrc_ = wglCreateContext(hdc_);
    if (!hglrc_ || !wglMakeCurrent(hdc_, hglrc_)) return false;

    ImGui::CreateContext();
    io_ = &ImGui::GetIO();
    io_->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    loadChineseFont(*io_);

    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplOpenGL2_Init();
    imgui_initialized_ = true;

    ShowWindow(hwnd_, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd_);

    RECT rect;
    GetClientRect(hwnd_, &rect);
    window_width_ = rect.right - rect.left;
    window_height_ = rect.bottom - rect.top;

    pending_camera_params_ = params_.camera;
    last_fps_tick_ = std::chrono::steady_clock::now();
    return true;
}

void PureEventGUIApp::shutdown() {
    onStop();

    tex_event_frame_.destroy();
    tex_trajectory_.destroy();
    tex_speed_.destroy();
    tex_vx_.destroy();
    tex_vy_.destroy();

    if (imgui_initialized_) {
        ImGui_ImplOpenGL2_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        imgui_initialized_ = false;
    }
    if (hglrc_) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(hglrc_);
        hglrc_ = nullptr;
    }
    if (hwnd_ && hdc_) {
        ReleaseDC(hwnd_, hdc_);
        hdc_ = nullptr;
    }
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void PureEventGUIApp::applyHotParams() {
    if (!analyzer_) return;
    analyzer_->setTimeSurfaceParams(params_.time_surface);
    analyzer_->setAnalysisParams(params_.analysis);
}

void PureEventGUIApp::onStart() {
    if (session_state_ == SessionState::Running) return;

    pending_camera_params_ = params_.camera;
    camera_params_dirty_ = false;

    std::filesystem::create_directories(params_.camera.output_dir);

    camera_ = std::make_unique<dvs::DvsCameraDriver>();
    if (!camera_->open()) {
        status_message_ = "错误：无法打开 DVS 相机";
        camera_.reset();
        return;
    }

    const auto& cam = params_.camera;
    camera_->configureBias(cam.bias_diff_on, cam.bias_diff_off, cam.bias_hpf, cam.bias_refr);
    camera_->configureROI(cam.roi_x, cam.roi_y, cam.roi_w, cam.roi_h);
    camera_->configureEventTrailFilter(cam.etf_enable, cam.etf_threshold_ms);

    const int w = camera_->roiWidth();
    const int h = camera_->roiHeight();

    analyzer_ = std::make_unique<evt::MotionAnalyzer>(w, h);
    applyHotParams();
    analyzer_->setTrackerParams(params_.tracker);

    const std::string prefix = params_.camera.output_dir + "/motion_data";
    plot_renderer_ = std::make_unique<viz::PlotRenderer>(prefix);

    camera_->startStreaming([this](const dvs::Event* events, size_t count) {
        if (analyzer_) analyzer_->addEvents(events, count);
    });

    session_state_ = SessionState::Running;
    session_start_ = std::chrono::steady_clock::now();
    last_process_ = session_start_;
    last_chart_update_ = session_start_;
    recording_ = false;
    samples_.clear();
    status_message_ = "实时跟踪中";
}

void PureEventGUIApp::onStop() {
    if (session_state_ != SessionState::Running) return;

    if (camera_) {
        if (recording_) camera_->stopRecording();
        camera_->stopStreaming();
    }

    if (analyzer_ && plot_renderer_) {
        const std::string out = params_.camera.output_dir;
        analyzer_->saveCSV(out + "/motion_data.csv");
        if (!mat_traj_.empty()) cv::imwrite(out + "/motion_data_trajectory.png", mat_traj_);
        if (!mat_speed_.empty()) cv::imwrite(out + "/motion_data_speed_vs_time.png", mat_speed_);
        if (!mat_vx_.empty()) cv::imwrite(out + "/motion_data_vx_vs_time.png", mat_vx_);
        if (!mat_vy_.empty()) cv::imwrite(out + "/motion_data_vy_vs_time.png", mat_vy_);

        samples_ = analyzer_->snapshot();
        evt::runPostAnalysis(samples_, params_.analysis.scale_um_per_px, out);
        status_message_ = "会话已保存至 " + out;
    }

    camera_.reset();
    analyzer_.reset();
    recording_ = false;
    session_state_ = SessionState::Stopped;
    updateCharts();
}

void PureEventGUIApp::onToggleRecord() {
    if (session_state_ != SessionState::Running || !camera_) return;
    if (!recording_) {
        const std::string path = params_.camera.output_dir + "/recording.raw";
        if (camera_->startRecording(path)) {
            recording_ = true;
            status_message_ = "正在录制 .raw";
        }
    } else {
        camera_->stopRecording();
        recording_ = false;
        status_message_ = "录制已停止";
    }
}

void PureEventGUIApp::onExport() {
    if (samples_.empty() && analyzer_) {
        samples_ = analyzer_->snapshot();
    }
    if (samples_.empty()) {
        status_message_ = "无数据可导出";
        return;
    }
    if (analyzer_) {
        analyzer_->saveCSV(params_.camera.output_dir + "/motion_data.csv");
        status_message_ = "CSV 已导出";
    }
}

viz::ChartViewConfig PureEventGUIApp::chartViewConfig() const {
    viz::ChartViewConfig cfg;
    cfg.use_time_window = params_.display.chart_use_time_window;
    cfg.time_window_sec = std::max(0.1f, params_.display.chart_time_window_sec);
    return cfg;
}

void PureEventGUIApp::ensureMat(cv::Mat& mat, int w, int h) {
    w = std::max(64, w);
    h = std::max(64, h);
    if (mat.cols != w || mat.rows != h) {
        mat.create(h, w, CV_8UC3);
    }
}

PanelLayout PureEventGUIApp::computePanelLayout(float display_w, float display_h) const {
    PanelLayout L;
    const float menu_h = ImGui::GetFrameHeight();
    const float toolbar_h = 38.0f;
    const float live_h = 28.0f;
    const float status_h = 28.0f;
    const float gap = 4.0f;

    const float top_y = menu_h + toolbar_h + gap;
    const float bottom_y = display_h - status_h - live_h - gap;
    const float display_height = bottom_y - top_y;

    const float params_w = params_.display.params_sidebar_visible
                               ? params_.display.params_sidebar_width_px : 0.0f;
    const float content_x = gap + params_w + (params_w > 0 ? gap : 0);
    const float content_w = display_w - content_x - gap;

    const float image_w = content_w * params_.display.image_panel_ratio;
    const float chart_w = content_w - image_w - gap;
    const float image_row_h = (display_height - gap) / 2.0f;

    const float r1_h = display_height * 0.36f;
    const float r2_h = (display_height - r1_h - gap * 2) / 2.0f;
    const float r3_h = r2_h;

    auto px = [](float v) { return std::max(64, static_cast<int>(std::floor(v))); };

    L.event_w = px(image_w);
    L.event_h = px(image_row_h);
    L.traj_w = px(image_w);
    L.traj_h = px(image_row_h);
    L.speed_w = px(chart_w);
    L.speed_h = px(r1_h);
    L.vx_w = px(chart_w);
    L.vx_h = px(r2_h);
    L.vy_w = px(chart_w);
    L.vy_h = px(r3_h);
    (void)top_y;
    return L;
}

void PureEventGUIApp::refreshPanelLayout() {
    const ImVec2 display = io_ ? io_->DisplaySize : ImVec2(
        static_cast<float>(window_width_), static_cast<float>(window_height_));
    panel_layout_ = computePanelLayout(display.x, display.y);
}

void PureEventGUIApp::updateCharts() {
    if (!plot_renderer_ || samples_.size() < 2) return;

    const bool layout_changed =
        panel_layout_.traj_w != last_drawn_layout_.traj_w ||
        panel_layout_.traj_h != last_drawn_layout_.traj_h ||
        panel_layout_.speed_w != last_drawn_layout_.speed_w ||
        panel_layout_.speed_h != last_drawn_layout_.speed_h ||
        panel_layout_.vx_w != last_drawn_layout_.vx_w ||
        panel_layout_.vx_h != last_drawn_layout_.vx_h ||
        panel_layout_.vy_w != last_drawn_layout_.vy_w ||
        panel_layout_.vy_h != last_drawn_layout_.vy_h;

    const auto now = std::chrono::steady_clock::now();
    const int chart_ms = params_.display.chart_refresh_ms;
    if (!layout_changed &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_chart_update_).count() < chart_ms) {
        return;
    }

    ensureMat(mat_traj_, panel_layout_.traj_w, panel_layout_.traj_h);
    ensureMat(mat_speed_, panel_layout_.speed_w, panel_layout_.speed_h);
    ensureMat(mat_vx_, panel_layout_.vx_w, panel_layout_.vx_h);
    ensureMat(mat_vy_, panel_layout_.vy_w, panel_layout_.vy_h);

    const viz::ChartViewConfig view = chartViewConfig();
    plot_renderer_->drawTrajectory(mat_traj_, samples_, analyzer_status_, view);
    plot_renderer_->drawSpeedVsTime(mat_speed_, samples_, view);
    plot_renderer_->drawVxVsTime(mat_vx_, samples_, view);
    plot_renderer_->drawVyVsTime(mat_vy_, samples_, view);

    last_drawn_layout_ = panel_layout_;
    last_chart_update_ = now;
}

void PureEventGUIApp::pollLiveProcessing() {
    if (session_state_ != SessionState::Running || !analyzer_) return;

    const auto now = std::chrono::steady_clock::now();
    const int interval = params_.time_surface.process_interval_ms;
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_process_).count() >= interval) {
        analyzer_->processFrame();
        last_process_ = now;
    }

    samples_ = analyzer_->snapshot();
    analyzer_status_ = analyzer_->status();
    analyzer_->getDebugFrame(mat_event_);
    updateCharts();
}

void PureEventGUIApp::updateTextures() {
    if (!mat_event_.empty()) tex_event_frame_.update(mat_event_);
    if (!mat_traj_.empty()) tex_trajectory_.update(mat_traj_);
    if (!mat_speed_.empty()) tex_speed_.update(mat_speed_);
    if (!mat_vx_.empty()) tex_vx_.update(mat_vx_);
    if (!mat_vy_.empty()) tex_vy_.update(mat_vy_);
}

void PureEventGUIApp::renderMenuBar() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("文件")) {
            if (ImGui::MenuItem("导出 CSV", "Ctrl+E")) onExport();
            ImGui::Separator();
            if (ImGui::MenuItem("退出", "Alt+F4")) PostQuitMessage(0);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("视图")) {
            ImGui::MenuItem("参数栏", "Ctrl+P", &params_.display.params_sidebar_visible);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("工具")) {
            if (ImGui::MenuItem("开始", "F5", false, session_state_ != SessionState::Running))
                onStart();
            if (ImGui::MenuItem("停止", "F6", false, session_state_ == SessionState::Running))
                onStop();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("帮助")) {
            ImGui::MenuItem("关于", nullptr, false, false);
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
}

void PureEventGUIApp::renderToolbar() {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    const float menu_h = ImGui::GetFrameHeight();
    ImGui::SetNextWindowPos(ImVec2(0, menu_h));
    ImGui::SetNextWindowSize(ImVec2(display.x, 38));

    ImGui::Begin("Toolbar", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    const bool running = (session_state_ == SessionState::Running);
    if (ImGui::Button("开始") && !running) onStart();
    ImGui::SameLine();
    if (ImGui::Button("停止") && running) onStop();
    ImGui::SameLine();
    if (ImGui::Button(recording_ ? "停止录制" : "录制")) onToggleRecord();
    ImGui::SameLine();
    if (ImGui::Button("参数")) {
        params_.display.params_sidebar_visible = !params_.display.params_sidebar_visible;
    }
    ImGui::SameLine();
    if (ImGui::Button("导出")) onExport();

    ImGui::End();
}

void PureEventGUIApp::renderParamsSidebar() {
    const bool running = (session_state_ == SessionState::Running);

    if (ImGui::CollapsingHeader("相机", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool cam_changed = false;
        cam_changed |= ImGui::InputInt("ON 对比度", &params_.camera.bias_diff_on);
        cam_changed |= ImGui::InputInt("OFF 对比度", &params_.camera.bias_diff_off);
        cam_changed |= ImGui::InputInt("高通滤波", &params_.camera.bias_hpf);
        cam_changed |= ImGui::InputInt("不应期", &params_.camera.bias_refr);
        cam_changed |= ImGui::InputInt("ROI X", &params_.camera.roi_x);
        cam_changed |= ImGui::InputInt("ROI Y", &params_.camera.roi_y);
        cam_changed |= ImGui::InputInt("ROI 宽", &params_.camera.roi_w);
        cam_changed |= ImGui::InputInt("ROI 高", &params_.camera.roi_h);
        cam_changed |= ImGui::Checkbox("拖尾滤波", &params_.camera.etf_enable);
        cam_changed |= ImGui::InputInt("拖尾窗口(ms)", &params_.camera.etf_threshold_ms);

        char out_buf[512] = {};
        strncpy_s(out_buf, params_.camera.output_dir.c_str(), sizeof(out_buf) - 1);
        if (ImGui::InputText("输出目录", out_buf, sizeof(out_buf))) {
            params_.camera.output_dir = out_buf;
            cam_changed = true;
        }
        if (cam_changed && running) {
            camera_params_dirty_ = true;
            status_message_ = "相机参数已修改 — 请先停止再重新开始";
        }
    }

    if (ImGui::CollapsingHeader("时间表面", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::InputDouble("衰减 tau (us)", &params_.time_surface.timesurface_tau_us)) {
            applyHotParams();
        }
        if (ImGui::InputInt("处理间隔 (ms)", &params_.time_surface.process_interval_ms)) {
            params_.time_surface.process_interval_ms = std::max(1, params_.time_surface.process_interval_ms);
        }
        if (ImGui::InputInt("模糊核", &params_.time_surface.gaussian_blur_ksize)) {
            if (params_.time_surface.gaussian_blur_ksize % 2 == 0)
                params_.time_surface.gaussian_blur_ksize += 1;
            applyHotParams();
        }
    }

    if (ImGui::CollapsingHeader("特征跟踪 (KLT)")) {
        bool tr_changed = false;
        tr_changed |= ImGui::InputInt("最大角点数", &params_.tracker.max_corners);
        tr_changed |= ImGui::InputInt("LK 窗口", &params_.tracker.lk_window);
        tr_changed |= ImGui::InputInt("最少特征数", &params_.tracker.min_features);
        tr_changed |= ImGui::InputInt("重检测阈值", &params_.tracker.redetect_features);
        tr_changed |= ImGui::InputFloat("角点质量", &params_.tracker.quality_level, 0.01f, 0.05f);
        tr_changed |= ImGui::InputFloat("角点间距", &params_.tracker.min_distance, 1.0f, 2.0f);
        if (tr_changed && analyzer_) {
            analyzer_->setTrackerParams(params_.tracker);
            status_message_ = "KLT 参数已更新（特征点已重置）";
        }
    }

    if (ImGui::CollapsingHeader("运动分析", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::InputFloat("标定 (um/px)", &params_.analysis.scale_um_per_px, 0.01f, 0.1f))
            applyHotParams();
        if (ImGui::InputInt("速度平滑窗", &params_.analysis.smooth_window))
            applyHotParams();
        if (ImGui::InputFloat("超速阈值", &params_.analysis.overspeed_warn_px))
            applyHotParams();
        if (ImGui::InputFloat("位移死区", &params_.analysis.frame_disp_deadband_px))
            applyHotParams();
        if (ImGui::InputFloat("跳变拒绝", &params_.analysis.max_frame_step_px))
            applyHotParams();
        if (ImGui::InputFloat("速度死区", &params_.analysis.speed_deadband_um_s))
            applyHotParams();
        if (ImGui::InputFloat("ZUPT 事件率", &params_.analysis.zupt_event_rate))
            applyHotParams();
        if (ImGui::InputFloat("ZUPT 速度", &params_.analysis.zupt_speed))
            applyHotParams();
        if (ImGui::InputInt("ZUPT 特征数", &params_.analysis.zupt_features))
            applyHotParams();
        if (ImGui::InputInt("ZUPT 确认帧", &params_.analysis.zupt_consecutive))
            applyHotParams();
    }

    if (ImGui::CollapsingHeader("图表显示", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("启用时间窗口", &params_.display.chart_use_time_window);
        ImGui::BeginDisabled(!params_.display.chart_use_time_window);
        if (ImGui::SliderFloat("窗口长度 (s)", &params_.display.chart_time_window_sec,
                               0.5f, 120.0f, "%.1f s")) {
            params_.display.chart_time_window_sec =
                std::max(0.1f, params_.display.chart_time_window_sec);
            last_chart_update_ = {};
        }
        if (ImGui::InputFloat("窗口长度 (s)", &params_.display.chart_time_window_sec, 0.5f, 5.0f, "%.1f")) {
            params_.display.chart_time_window_sec =
                std::max(0.1f, params_.display.chart_time_window_sec);
            last_chart_update_ = {};
        }
        ImGui::EndDisabled();
        if (!params_.display.chart_use_time_window) {
            ImGui::TextDisabled("当前: 显示全程时间轴");
        } else {
            ImGui::TextDisabled("当前: 显示最近 %.1f 秒", params_.display.chart_time_window_sec);
        }
        if (ImGui::Button("立即刷新图表")) {
            last_chart_update_ = {};
            last_drawn_layout_ = {};
            updateCharts();
        }
    }
}

static void renderTexturePanel(const char* id, GLTexture& tex, ImVec2 pos, ImVec2 size) {
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin(id, nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);

    if (tex.id != 0) {
        ImGui::Image((ImTextureID)(intptr_t)tex.id, size);
    } else {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(240, 240, 240, 255));
        dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(0, 0, 0, 255));
        dl->AddText(ImVec2(p.x + size.x * 0.38f, p.y + size.y * 0.48f),
                    IM_COL32(100, 100, 100, 255), "No data");
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void PureEventGUIApp::renderMainDisplay() {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    const float menu_h = ImGui::GetFrameHeight();
    const float toolbar_h = 38.0f;
    const float live_h = 28.0f;
    const float status_h = 28.0f;
    const float gap = 4.0f;

    const float top_y = menu_h + toolbar_h + gap;
    const float bottom_y = display.y - status_h - live_h - gap;
    const float display_height = bottom_y - top_y;

    const float params_w = params_.display.params_sidebar_visible
                               ? params_.display.params_sidebar_width_px : 0.0f;
    const float content_x = gap + params_w + (params_w > 0 ? gap : 0);
    const float content_w = display.x - content_x - gap;

    const float image_w = content_w * params_.display.image_panel_ratio;
    const float chart_w = content_w - image_w - gap;
    const float image_row_h = (display_height - gap) / 2.0f;

    const float r1_h = display_height * 0.36f;
    const float r2_h = (display_height - r1_h - gap * 2) / 2.0f;
    const float r3_h = r2_h;

    if (params_w > 0) {
        ImGui::SetNextWindowPos(ImVec2(gap, top_y));
        ImGui::SetNextWindowSize(ImVec2(params_w, display_height));
        ImGui::Begin("参数", nullptr,
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoResize);
        ImGui::BeginChild("ParamsScroll", ImVec2(0, 0), false,
                          ImGuiWindowFlags_AlwaysVerticalScrollbar);
        renderParamsSidebar();
        ImGui::EndChild();
        ImGui::End();
    }

    renderTexturePanel("###panel_event", tex_event_frame_,
                       ImVec2(content_x, top_y), ImVec2(image_w, image_row_h));

    renderTexturePanel("###panel_traj", tex_trajectory_,
                       ImVec2(content_x, top_y + image_row_h + gap), ImVec2(image_w, image_row_h));

    renderTexturePanel("###panel_speed", tex_speed_,
                       ImVec2(content_x + image_w + gap, top_y), ImVec2(chart_w, r1_h));

    renderTexturePanel("###panel_vx", tex_vx_,
                       ImVec2(content_x + image_w + gap, top_y + r1_h + gap), ImVec2(chart_w, r2_h));

    renderTexturePanel("###panel_vy", tex_vy_,
                       ImVec2(content_x + image_w + gap, top_y + r1_h + r2_h + gap * 2),
                       ImVec2(chart_w, r3_h));
}

void PureEventGUIApp::renderLiveBar() {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    const float status_h = 28.0f;
    const float live_h = 28.0f;
    const float y = display.y - status_h - live_h;

    ImGui::SetNextWindowPos(ImVec2(0, y));
    ImGui::SetNextWindowSize(ImVec2(display.x, live_h));
    ImGui::Begin("LiveBar", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    if (session_state_ == SessionState::Running) {
        ImGui::Text("LIVE: 已运行 %s | events=%llu | rate=%d/ms | features=%d",
                    formatElapsed(session_start_).c_str(),
                    static_cast<unsigned long long>(analyzer_status_.total_events),
                    analyzer_status_.event_rate,
                    analyzer_status_.n_features);
        if (analyzer_status_.overspeed) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1, 0.3f, 0.3f, 1), "| 超速警告");
        }
        if (analyzer_status_.zupt_active) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.3f, 1, 0.3f, 1), "| ZUPT");
        }
    } else {
        ImGui::Text("未运行 — 点击「开始」启动实时跟踪");
    }
    ImGui::End();
}

void PureEventGUIApp::renderStatusBar() {
    ImVec2 display = ImGui::GetIO().DisplaySize;
    const float status_h = 28.0f;

    ImGui::SetNextWindowPos(ImVec2(0, display.y - status_h));
    ImGui::SetNextWindowSize(ImVec2(display.x, status_h));
    ImGui::Begin("Status", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    const char* cam_str = (session_state_ == SessionState::Running) ? "OK" : "--";
    ImGui::Text("%s | 相机: %s | ROI: %dx%d | 标定: %.2f um/px | UI FPS: %.0f",
                status_message_.c_str(), cam_str,
                params_.camera.roi_w, params_.camera.roi_h,
                params_.analysis.scale_um_per_px, ui_fps_);
    ImGui::End();
}

void PureEventGUIApp::renderUI() {
    renderMenuBar();
    renderToolbar();
    renderMainDisplay();
    renderLiveBar();
    renderStatusBar();
}

void PureEventGUIApp::run() {
    while (true) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) return;
        }

        ImGui_ImplOpenGL2_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        refreshPanelLayout();
        pollLiveProcessing();
        if (session_state_ != SessionState::Running && samples_.size() >= 2) {
            updateCharts();
        }
        updateTextures();

        if (ImGui::IsKeyPressed(ImGuiKey_P) && ImGui::GetIO().KeyCtrl) {
            params_.display.params_sidebar_visible = !params_.display.params_sidebar_visible;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F5) && session_state_ != SessionState::Running)
            onStart();
        if (ImGui::IsKeyPressed(ImGuiKey_F6) && session_state_ == SessionState::Running)
            onStop();

        renderUI();

        ImGui::Render();
        glViewport(0, 0, window_width_, window_height_);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
        SwapBuffers(hdc_);

        ++ui_frame_count_;
        const auto now = std::chrono::steady_clock::now();
        const auto fps_dt = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_fps_tick_).count();
        if (fps_dt >= 1000) {
            ui_fps_ = ui_frame_count_ * 1000.0f / static_cast<float>(fps_dt);
            ui_frame_count_ = 0;
            last_fps_tick_ = now;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}
