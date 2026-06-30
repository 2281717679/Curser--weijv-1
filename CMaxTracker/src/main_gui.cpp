/**
 * CMaxTracker GUI - Dear ImGui + OpenGL Version
 * 
 * Features:
 * - Single window with four display areas
 * - File selection dialog
 * - Background processing with progress bar
 * - Playback controls with timeline scrubbing
 */

#include <windows.h>
#include <commdlg.h>
#include <GL/gl.h>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl2.h"

#include <opencv2/opencv.hpp>
#include <opencv2/highgui.hpp>

#include <iostream>
#include <string>
#include <vector>
#include <memory>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <sstream>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <string>

// Core modules
#include "dvs_event.h"
#include "cmax_engine.h"
#include "cmax_engine_opencl.h"
#include "cmax_engine_ceres.h"
#ifdef USE_CUDA
#include "cmax_engine_cuda.cuh"
#endif
#include "visualizer.h"

// Engine type selection
enum class EngineType {
    CPU_ORIGINAL,
    GPU_OPENCL,
    OPTIMIZATION_CERES,
#ifdef USE_CUDA
    GPU_CUDA
#endif
};

// Dvsense SDK
#include "DvsenseDriver/FileReader/DvsFileReader.h"
#include "DvsenseBase/EventBase/EventTypes.hpp"

// OpenGL texture helper
struct GLTexture {
    GLuint id = 0;
    int width = 0;
    int height = 0;
    
    void create(int w, int h) {
        if (id == 0) glGenTextures(1, &id);
        width = w;
        height = h;
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    }
    
    void update(const cv::Mat& image) {
        if (image.empty()) return;
        cv::Mat rgb;
        if (image.channels() == 1) {
            cv::cvtColor(image, rgb, cv::COLOR_GRAY2RGB);
        } else if (image.channels() == 3) {
            cv::cvtColor(image, rgb, cv::COLOR_BGR2RGB);
        } else if (image.channels() == 4) {
            cv::cvtColor(image, rgb, cv::COLOR_BGRA2RGB);
        } else {
            rgb = image;
        }
        
        if (rgb.cols != width || rgb.rows != height) {
            create(rgb.cols, rgb.rows);
        }
        
        glBindTexture(GL_TEXTURE_2D, id);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, rgb.cols, rgb.rows, GL_RGB, GL_UNSIGNED_BYTE, rgb.data);
    }
    
    void destroy() {
        if (id != 0) {
            glDeleteTextures(1, &id);
            id = 0;
        }
    }
};

// Result data structure - optimized for memory
struct ProcessedBatch {
    uint64_t timestamp;
    float time_s;
    std::vector<dvs::Event> events;  // 只存储最近几个批次的事件
    int event_count;  // 事件数量统计
    cv::Mat iwe_image;  // 存储低分辨率 IWE（640x360）节省内存
    dvs::MotionEstimate motion;
    dvs::MotionSample sample;
    int batch_index;
    float raw_vx_pps = 0.0f;  // 原始未滤波速度（用于对比）
    float raw_vy_pps = 0.0f;
    bool filtered = false;     // 是否应用了滤波
    
    // 内存优化：限制事件数据大小
    void shrink_to_fit() {
        events.shrink_to_fit();
    }
};

// Forward declaration - Convert SDK Event2D to our Event format
dvs::Event convertSdkEvent(const dvsense::Event2D& e);

// Application states
enum class AppState {
    IDLE,           // Waiting for file selection
    LOADING,        // Loading file info
    PROCESSING,     // Processing data
    PAUSED,         // Processing paused
    READY,          // Ready to play
    PLAYING         // Playing back
};

// Main application class
class CMaxGUIApp {
public:
    CMaxGUIApp() = default;
    ~CMaxGUIApp() { shutdown(); }
    
    bool initialize(int width, int height, const char* title);
    void run();
    void shutdown();
    
private:
    // Window and GL
    HWND hwnd_ = nullptr;
    HDC hdc_ = nullptr;
    HGLRC hglrc_ = nullptr;
    int window_width_ = 1280;
    int window_height_ = 720;

    // Image dimensions (for IWE size display)
    int W_ = 1280;
    int H_ = 720;
    
    // ImGui
    ImGuiIO* io_ = nullptr;
    bool imgui_initialized_ = false;
    
    // App state
    AppState state_ = AppState::IDLE;
    std::string current_file_path_;
    std::string status_message_ = "Ready - Click 'Open File' to load data";
    
    // Processing data
    std::vector<ProcessedBatch> batches_;
    std::atomic<int> current_batch_index_{0};
    std::atomic<int> total_batches_{0};
    std::atomic<bool> processing_cancelled_{false};
    std::atomic<float> processing_progress_{0.0f};
    
    // Processing thread
    std::unique_ptr<std::thread> processing_thread_;
    std::mutex batches_mutex_;
    
    // Display textures - 5画面布局
    GLTexture tex_raw_events_;           // 1. 原画面
    GLTexture tex_iwe_;                  // 2. 处理后的画面
    GLTexture tex_trajectory_;           // 3. 总位移路线轨迹
    GLTexture tex_x_displacement_;       // 4. X轴位移幅度
    GLTexture tex_y_displacement_;       // 5. Y轴位移幅度
    
    // Playback control
    float playback_speed_ = 1.0f;
    bool loop_playback_ = true;
    std::chrono::steady_clock::time_point last_frame_time_;
    
    // 处理模式枚举
    enum class ProcessingMode {
        MODE1_DEFAULT,      // 模式1：默认配置，快速处理
        MODE2_HIGH_PRECISION  // 模式2：高精度三层网格搜索
    };

    // 三层网格搜索配置（仅模式2使用）
    struct MultiLevelConfig {
        // 第一层：大范围粗搜
        float coarse_range = 300.0f;      // ±300
        int coarse_steps = 20;              // 20x20 = 400点
        
        // 第二层：中范围精搜
        float medium_range = 50.0f;         // ±50
        int medium_steps = 25;              // 25x25 = 625点
        
        // 第三层：小范围极精搜
        float fine_range = 5.0f;            // ±5
        int fine_steps = 20;                // 20x20 = 400点
        
        // 子像素插值
        bool enable_subpixel = true;        // 启用抛物线插值
    };

    // Parameters - for general motion detection (both X and Y directions)
    struct Params {
        // X and Y direction velocity search ranges
        float vx_min = -300.0f;   // X direction search range
        float vx_max = 300.0f;
        float vy_min = -300.0f;   // Y direction search range (expanded for full motion detection)
        float vy_max = 300.0f;
        
        // Output displacement in pixel units (px) for post-processing calibration
        // User will calibrate externally using exported data
        float scale_um_per_px = 1.0f;  // 1.0 means displacement is in PIXELS

        uint64_t batch_time_us = 50000;  // 50ms batch for stable motion estimation
        int playback_fps = 30;

        // 对于规律运动，可以适当减小搜索步数（运动较稳定）
        int coarse_steps = 4;     // 4x4网格，通常足够
        int fine_steps = 2;       // 2x2细搜索

        // IWE 质量设置 - 规律纹理建议高质量
        int iwe_downsample = 1;   // 不降采样，保持清晰纹理
        bool fast_mode = false;   // 关闭快速模式，追求精度
        int max_events_per_batch = 0;  // 0=使用所有事件（规律纹理通常事件密集）
        
        // 速度平滑滤波 - 消除异常跳变
        bool enable_velocity_filter = true;  // 启用速度滤波
        float filter_alpha = 0.3f;           // 低通滤波系数 (0.1=强平滑, 0.5=弱平滑)
        
        // 简单参数 - 移除复杂的位移模式选项
        bool show_processed_only = true;  // 只显示处理后的有效区域
        
        // 模式2专用配置
        MultiLevelConfig multi_level;  // 三层网格配置
        
        // 应用模式预设
        void applyMode(ProcessingMode mode) {
            if (mode == ProcessingMode::MODE1_DEFAULT) {
                // 模式1：默认配置
                vx_min = -300.0f; vx_max = 300.0f;
                vy_min = -300.0f; vy_max = 300.0f;
                coarse_steps = 4;
                fine_steps = 2;
                enable_velocity_filter = true;
                filter_alpha = 0.3f;
            } else {
                // 模式2：高精度配置（范围保持全向，增加密度）
                vx_min = -300.0f; vx_max = 300.0f;
                vy_min = -300.0f; vy_max = 300.0f;
                // 注意：coarse_steps/fine_steps在模式2下不使用
                // 使用 multi_level 配置的三层搜索
                enable_velocity_filter = true;
                filter_alpha = 0.2f;  // 模式2使用更强的平滑
            }
        }
    } params_;
    
    // 当前处理模式
    ProcessingMode processing_mode_ = ProcessingMode::MODE1_DEFAULT;
    bool show_params_window_ = false;
    
    // Engine selection
    EngineType engine_type_ = EngineType::OPTIMIZATION_CERES;  // 默认使用优化引擎
    std::unique_ptr<cmax::CMaxEngineOpenCL> engine_opencl_;
    std::unique_ptr<cmax::CMaxEngineCeres> engine_ceres_;
#ifdef USE_CUDA
    std::unique_ptr<cmax::CMaxEngineCUDA> engine_cuda_;
#endif
    bool gpu_available_ = false;

    // Performance metrics
    double avg_processing_time_ms_ = 0.0;
    double total_processing_time_ms_ = 0.0;
    int processed_batch_count_ = 0;
    
    // 速度滤波状态
    float filtered_vx_ = 0.0f;
    float filtered_vy_ = 0.0f;
    bool first_velocity_ = true;
    
    // Methods
    void renderUI();
    void renderMenuBar();
    void renderToolbar();
    void renderMainDisplay();
    void renderPlaybackBar();
    void renderStatusBar();
    void renderParamsWindow();
    
    void openFileDialog();
    void startProcessing();
    void stopProcessing();
    void processFile(const std::string& filepath);
    
    // 保存/加载分析结果
    void saveResultsDialog();
    void loadResultsDialog();
    bool saveResults(const std::string& filepath);
    bool loadResults(const std::string& filepath);
    void exportToCSV();
    
    void updateDisplayTextures();
    void playNextFrame();
    
    static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

// Forward declare message handler
extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Win32 window procedure
LRESULT WINAPI CMaxGUIApp::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;
    
    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED && ImGui::GetCurrentContext()) {
            // Update ImGui display size only if context exists
            RECT rect;
            GetClientRect(hWnd, &rect);
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2((float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) // Disable ALT application menu
            return 0;
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

// Initialize application
bool CMaxGUIApp::initialize(int width, int height, const char* title) {
    window_width_ = width;
    window_height_ = height;
    
    // Create application window
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, 
        GetModuleHandle(nullptr), nullptr, nullptr, nullptr, nullptr, 
        L"CMaxTrackerGUI", nullptr };
    
    if (!::RegisterClassExW(&wc)) {
        std::cerr << "Failed to register window class\n";
        return false;
    }
    
    // Get screen size for maximized window
    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    
    hwnd_ = ::CreateWindowW(wc.lpszClassName, L"CMaxTracker - Event Motion Analysis",
        WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, 
        CW_USEDEFAULT, CW_USEDEFAULT, screenWidth, screenHeight, 
        nullptr, nullptr, wc.hInstance, nullptr);
    
    if (!hwnd_) {
        std::cerr << "Failed to create window, error: " << GetLastError() << "\n";
        return false;
    }
    
    // Initialize OpenGL
    hdc_ = ::GetDC(hwnd_);
    if (!hdc_) {
        std::cerr << "Failed to get device context\n";
        return false;
    }
    
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    
    int pixel_format = ::ChoosePixelFormat(hdc_, &pfd);
    if (!pixel_format) {
        std::cerr << "Failed to choose pixel format\n";
        return false;
    }
    
    if (!::SetPixelFormat(hdc_, pixel_format, &pfd)) {
        std::cerr << "Failed to set pixel format\n";
        return false;
    }
    
    hglrc_ = wglCreateContext(hdc_);
    if (!hglrc_) {
        std::cerr << "Failed to create OpenGL context\n";
        return false;
    }
    
    if (!wglMakeCurrent(hdc_, hglrc_)) {
        std::cerr << "Failed to make OpenGL context current\n";
        return false;
    }
    
    std::cout << "OpenGL initialized successfully\n";
    
    // Initialize ImGui
    ImGuiContext* ctx = ImGui::CreateContext();
    if (!ctx) {
        std::cerr << "Failed to create ImGui context\n";
        return false;
    }
    ImGui::SetCurrentContext(ctx);
    io_ = &ImGui::GetIO();
    io_->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    
    // Setup ImGui style
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 5.0f;
    style.FrameRounding = 3.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    
    // Setup Platform/Renderer backends
    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplOpenGL2_Init();
    
    imgui_initialized_ = true;
    
    // Show window maximized
    ::ShowWindow(hwnd_, SW_SHOWMAXIMIZED);
    ::UpdateWindow(hwnd_);
    
    // Get actual client area size
    RECT rect;
    GetClientRect(hwnd_, &rect);
    window_width_ = rect.right - rect.left;
    window_height_ = rect.bottom - rect.top;
    
    return true;
}

// Shutdown
void CMaxGUIApp::shutdown() {
    // Cleanup processing thread
    processing_cancelled_ = true;
    if (processing_thread_ && processing_thread_->joinable()) {
        processing_thread_->join();
    }
    
    // Cleanup textures
    tex_raw_events_.destroy();
    tex_iwe_.destroy();
    tex_trajectory_.destroy();
    tex_x_displacement_.destroy();
    tex_y_displacement_.destroy();
    
    // Cleanup ImGui only if initialized
    if (imgui_initialized_) {
        ImGui_ImplOpenGL2_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    
    // Cleanup GL and window
    if (hglrc_) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(hglrc_);
    }
    if (hwnd_ && hdc_) {
        ::ReleaseDC(hwnd_, hdc_);
    }
    if (hwnd_) {
        ::DestroyWindow(hwnd_);
    }
}

// Open file dialog
void CMaxGUIApp::openFileDialog() {
    OPENFILENAMEA ofn;
    char szFile[260] = {0};
    
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "RAW Files\0*.raw\0All Files\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = nullptr;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = nullptr;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
    
    if (GetOpenFileNameA(&ofn)) {
        current_file_path_ = szFile;
        status_message_ = "File selected: " + current_file_path_;
        startProcessing();
    }
}

// Start processing thread
void CMaxGUIApp::startProcessing() {
    if (current_file_path_.empty()) return;
    
    // Clear previous data
    {
        std::lock_guard<std::mutex> lock(batches_mutex_);
        batches_.clear();
    }
    current_batch_index_ = 0;
    total_batches_ = 0;
    processing_progress_ = 0.0f;
    processing_cancelled_ = false;
    
    // 重置速度滤波状态
    filtered_vx_ = 0.0f;
    filtered_vy_ = 0.0f;
    first_velocity_ = true;
    
    state_ = AppState::PROCESSING;
    status_message_ = "Processing...";
    
    // Launch processing thread
    processing_thread_ = std::make_unique<std::thread>(
        &CMaxGUIApp::processFile, this, current_file_path_
    );
}

// Stop processing
void CMaxGUIApp::stopProcessing() {
    processing_cancelled_ = true;
    if (processing_thread_ && processing_thread_->joinable()) {
        processing_thread_->join();
    }
    state_ = AppState::IDLE;
    status_message_ = "Processing cancelled";
}

// Process file (runs in background thread)
void CMaxGUIApp::processFile(const std::string& filepath) {
    try {
        // Create file reader
        dvsense::DvsFile reader = dvsense::DvsFileReader::createFileReader(filepath);
        
        if (!reader->loadFile()) {
            status_message_ = "Error: Failed to load file!";
            state_ = AppState::IDLE;
            return;
        }
        
        // Get file info
        int img_width = reader->getWidth();
        int img_height = reader->getHeight();
        W_ = img_width;
        H_ = img_height;
        dvsense::TimeStamp start_ts, end_ts;
        reader->getStartTimeStamp(start_ts);
        reader->getEndTimeStamp(end_ts);
        
        // Initialize selected engine
        std::unique_ptr<cmax::CMaxEngine> cpu_engine;

        if (engine_type_ == EngineType::GPU_OPENCL) {
            engine_opencl_ = std::make_unique<cmax::CMaxEngineOpenCL>(
                img_width, img_height,
                params_.vx_min, params_.vx_max,
                params_.vy_min, params_.vy_max,
                params_.coarse_steps, params_.fine_steps);
            gpu_available_ = engine_opencl_->isGPUAvailable();
            if (!gpu_available_) {
                std::cerr << "[WARN] GPU not available, falling back to CPU\n";
            }
        }
#ifdef USE_CUDA
        else if (engine_type_ == EngineType::GPU_CUDA) {
            std::cout << "[Main] Creating CUDA engine...\n";
            engine_cuda_ = std::make_unique<cmax::CMaxEngineCUDA>(
                img_width, img_height,
                params_.vx_min, params_.vx_max,
                params_.vy_min, params_.vy_max,
                params_.coarse_steps, params_.fine_steps);
            gpu_available_ = engine_cuda_->isAvailable();
            if (gpu_available_) {
                engine_cuda_->printGPUInfo();
                std::cout << "[CUDA] Engine ready - Expecting 10-50x speedup!\n";
            } else {
                std::cerr << "[WARN] CUDA not available, creating CPU fallback\n";
                // Create CPU engine as fallback
                cpu_engine = std::make_unique<cmax::CMaxEngine>(img_width, img_height,
                                                  params_.vx_min, params_.vx_max,
                                                  params_.vy_min, params_.vy_max,
                                                  params_.coarse_steps, params_.fine_steps);
            }
        }
#endif
        else if (engine_type_ == EngineType::OPTIMIZATION_CERES) {
            if (processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION) {
                // 模式2：强制使用CPU基础引擎的三层搜索
                std::cerr << "[INFO] Mode 2 High Precision: Using CPU 3-Level Grid Search\n";
                cpu_engine = std::make_unique<cmax::CMaxEngine>(img_width, img_height,
                                                  params_.vx_min, params_.vx_max,
                                                  params_.vy_min, params_.vy_max,
                                                  params_.coarse_steps, params_.fine_steps);
                cpu_engine->setHighPrecisionMode(true);
                cpu_engine->setMultiLevelParams(
                    params_.multi_level.coarse_range, params_.multi_level.coarse_steps,
                    params_.multi_level.medium_range, params_.multi_level.medium_steps,
                    params_.multi_level.fine_range, params_.multi_level.fine_steps,
                    params_.multi_level.enable_subpixel);
            } else {
                engine_ceres_ = std::make_unique<cmax::CMaxEngineCeres>(
                    img_width, img_height,
                    params_.vx_min, params_.vx_max,
                    params_.vy_min, params_.vy_max);
                // 启用快速模式
                engine_ceres_->setFastMode(params_.fast_mode, params_.iwe_downsample);
                if (params_.max_events_per_batch > 0) {
                    engine_ceres_->setMaxEvents(params_.max_events_per_batch);
                }
            }
        } else {
            cpu_engine = std::make_unique<cmax::CMaxEngine>(img_width, img_height,
                                              params_.vx_min, params_.vx_max,
                                              params_.vy_min, params_.vy_max,
                                              params_.coarse_steps, params_.fine_steps);
            // 设置处理模式
            cpu_engine->setHighPrecisionMode(processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION);
            if (processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION) {
                cpu_engine->setMultiLevelParams(
                    params_.multi_level.coarse_range, params_.multi_level.coarse_steps,
                    params_.multi_level.medium_range, params_.multi_level.medium_steps,
                    params_.multi_level.fine_range, params_.multi_level.fine_steps,
                    params_.multi_level.enable_subpixel);
            }
        }
        
        // State variables for displacement calculation
        float displacement_x = 0.0f;
        float displacement_y = 0.0f;
        uint64_t first_timestamp = 0;
        uint64_t last_timestamp = 0;
        bool first_batch = true;
        int batch_count = 0;
        
        // Estimate total batches for progress
        uint64_t total_duration = end_ts - start_ts;
        int estimated_batches = static_cast<int>(total_duration / params_.batch_time_us) + 1;
        total_batches_ = estimated_batches;
        
        // Process batches
        auto total_start_time = std::chrono::high_resolution_clock::now();
        
        while (!processing_cancelled_ && !reader->reachedEndOfEvents()) {
            auto batch_start_time = std::chrono::high_resolution_clock::now();
            
            // Get events for current time window
            auto events_ptr = reader->getNTimeEvents(params_.batch_time_us);
            
            if (events_ptr->empty()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            
        // Convert events
        std::vector<dvs::Event> batch;
        batch.reserve(events_ptr->size());
        for (const auto& e : *events_ptr) {
            batch.push_back(convertSdkEvent(e));
        }
            
            // Process with selected engine (with fallback)
            dvs::MotionEstimate estimate;
            if (engine_type_ == EngineType::GPU_OPENCL && gpu_available_) {
                estimate = engine_opencl_->estimate(batch);
            }
#ifdef USE_CUDA
            else if (engine_type_ == EngineType::GPU_CUDA && gpu_available_ && engine_cuda_) {
                estimate = engine_cuda_->estimate(batch);
            } else if (engine_type_ == EngineType::GPU_CUDA && !gpu_available_ && cpu_engine) {
                // CUDA failed, use CPU fallback
                estimate = cpu_engine->estimate(batch);
            }
#endif
            else if (engine_type_ == EngineType::OPTIMIZATION_CERES) {
                if (processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION && cpu_engine) {
                    // 模式2：使用CPU三层搜索
                    estimate = cpu_engine->estimate(batch);
                } else {
                    estimate = engine_ceres_->estimate(batch);
                }
            } else if (cpu_engine) {
                estimate = cpu_engine->estimate(batch);
            }
            
            // 速度滤波：应用低通滤波消除异常跳变
            float vx_filtered = estimate.vx_pps;
            float vy_filtered = estimate.vy_pps;
            
            if (params_.enable_velocity_filter && estimate.valid) {
                if (first_velocity_) {
                    // 第一个有效速度，直接初始化
                    filtered_vx_ = estimate.vx_pps;
                    filtered_vy_ = estimate.vy_pps;
                    first_velocity_ = false;
                } else {
                    // 检测异常跳变（速度突变超过3倍）
                    float vx_ratio = std::abs(estimate.vx_pps) / (std::abs(filtered_vx_) + 1.0f);
                    float vy_ratio = std::abs(estimate.vy_pps) / (std::abs(filtered_vy_) + 1.0f);
                    bool vx_jump = vx_ratio > 3.0f && std::abs(estimate.vx_pps - filtered_vx_) > 100.0f;
                    bool vy_jump = vy_ratio > 3.0f && std::abs(estimate.vy_pps - filtered_vy_) > 100.0f;
                    
                    if (vx_jump || vy_jump) {
                        // 检测到异常跳变，使用更强的平滑
                        std::cout << "[Filter] Jump detected! vx: " << filtered_vx_ << "->" << estimate.vx_pps
                                  << ", vy: " << filtered_vy_ << "->" << estimate.vy_pps << std::endl;
                        // 异常值只取30%权重
                        vx_filtered = filtered_vx_ * 0.7f + estimate.vx_pps * 0.3f;
                        vy_filtered = filtered_vy_ * 0.7f + estimate.vy_pps * 0.3f;
                    } else {
                        // 正常情况，使用配置的滤波系数
                        vx_filtered = filtered_vx_ * (1.0f - params_.filter_alpha) + estimate.vx_pps * params_.filter_alpha;
                        vy_filtered = filtered_vy_ * (1.0f - params_.filter_alpha) + estimate.vy_pps * params_.filter_alpha;
                    }
                }
                // 更新滤波状态
                filtered_vx_ = vx_filtered;
                filtered_vy_ = vy_filtered;
            }
            
            // Calculate displacement using FILTERED velocity - 简化计算，直接累加XY
            if (!first_batch) {
                uint64_t dt_us = batch.back().timestamp - last_timestamp;
                float dt_s = static_cast<float>(dt_us) * 1e-6f;
                
                if (estimate.valid) {
                    // 直接累加X和Y方向位移，不做任何模式限制
                    displacement_x += vx_filtered * params_.scale_um_per_px * dt_s;
                    displacement_y += vy_filtered * params_.scale_um_per_px * dt_s;
                }
            } else {
                first_timestamp = batch.front().timestamp;
                first_batch = false;
                first_velocity_ = true;  // 重置滤波状态
                displacement_x = 0.0f;  // 确保从0开始
                displacement_y = 0.0f;
            }
            last_timestamp = batch.back().timestamp;
            
            // Create sample - 存储滤波后的速度
            dvs::MotionSample sample;
            sample.timestamp_us = estimate.timestamp;
            sample.time_s = static_cast<float>(estimate.timestamp - first_timestamp) * 1e-6f;
            sample.vx_pps = vx_filtered;  // 使用滤波后的速度
            sample.vy_pps = vy_filtered;
            sample.speed_pps = std::sqrt(vx_filtered * vx_filtered + vy_filtered * vy_filtered);
            sample.variance = estimate.variance;
            sample.displacement_x = displacement_x;
            sample.displacement_y = displacement_y;
            sample.event_count = static_cast<int>(batch.size());
            
            // Get IWE image from engine (medium resolution for quality display)
            cv::Mat iwe_full;
            if (engine_type_ == EngineType::GPU_OPENCL && gpu_available_ && engine_opencl_) {
                engine_opencl_->getLastIWEColor(iwe_full);
            }
#ifdef USE_CUDA
            else if (engine_type_ == EngineType::GPU_CUDA && gpu_available_ && engine_cuda_) {
                engine_cuda_->getLastIWEColor(iwe_full);
            }
#endif
            else if (engine_type_ == EngineType::OPTIMIZATION_CERES && engine_ceres_) {
                engine_ceres_->getLastIWEColor(iwe_full);
            } else if (cpu_engine) {
                cpu_engine->getLastIWEColor(iwe_full);
            }

            // Debug: 输出速度估计和 IWE 状态
            if (batch_count < 5 || batch_count % 50 == 0) {
                std::cout << "[Batch " << batch_count << "] Events: " << batch.size()
                          << ", Valid: " << (estimate.valid ? "YES" : "NO")
                          << ", vx: " << estimate.vx_pps << ", vy: " << estimate.vy_pps
                          << ", Variance: " << estimate.variance
                          << ", IWE empty: " << iwe_full.empty() 
                          << ", IWE size: " << (iwe_full.empty() ? "N/A" : 
                              std::to_string(iwe_full.cols) + "x" + std::to_string(iwe_full.rows))
                          << std::endl;
            }

            // Resize to medium resolution (640x360) - 4x memory reduction but still clear
            cv::Mat iwe_medium;
            if (!iwe_full.empty()) {
                cv::resize(iwe_full, iwe_medium, cv::Size(640, 360), 0, 0, cv::INTER_LANCZOS4);
            }

            // Store batch result with medium-res IWE
            ProcessedBatch result;
            result.timestamp = estimate.timestamp;
            result.time_s = sample.time_s;
            result.event_count = static_cast<int>(batch.size());
            result.events = std::move(batch);
            result.iwe_image = iwe_medium.clone();  // 存储中等分辨率版本（640x360）
            result.motion = estimate;
            result.sample = sample;
            result.batch_index = batch_count;
            result.raw_vx_pps = estimate.vx_pps;  // 保存原始速度
            result.raw_vy_pps = estimate.vy_pps;
            result.filtered = params_.enable_velocity_filter && estimate.valid;
            
            {
                std::lock_guard<std::mutex> lock(batches_mutex_);
                batches_.push_back(std::move(result));
                
                // 内存管理：清理旧批次的事件数据，只保留最近50个批次
                const size_t MAX_STORED_BATCHES = 50;
                if (batches_.size() > MAX_STORED_BATCHES) {
                    // 清理最旧批次的事件数据（保留IWE图像用于回看）
                    size_t batches_to_clear = batches_.size() - MAX_STORED_BATCHES;
                    for (size_t i = 0; i < batches_to_clear && i < batches_.size(); ++i) {
                        batches_[i].events.clear();  // 释放事件内存
                        batches_[i].events.shrink_to_fit();
                    }
                }
            }
            
            batch_count++;
            processing_progress_ = static_cast<float>(batch_count) / estimated_batches;
            
            // Calculate batch processing time
            auto batch_end_time = std::chrono::high_resolution_clock::now();
            double batch_time_ms = std::chrono::duration<double, std::milli>(batch_end_time - batch_start_time).count();
            total_processing_time_ms_ += batch_time_ms;
            processed_batch_count_++;
            avg_processing_time_ms_ = total_processing_time_ms_ / processed_batch_count_;
            
            // Update status message every batch for visibility
            std::stringstream ss;
            ss << "Processing: " << batch_count << "/" << estimated_batches 
               << " (" << static_cast<int>(processing_progress_ * 100) << "%) - "
               << batch.size() << " events - "
               << std::fixed << std::setprecision(1) << batch_time_ms << "ms/batch"
               << " (avg: " << avg_processing_time_ms_ << "ms)";
            status_message_ = ss.str();
            
            // Yield to prevent UI freeze
            if (batch_count % 5 == 0) {
                std::this_thread::yield();
            }
        }
        
        auto total_end_time = std::chrono::high_resolution_clock::now();
        double total_time_s = std::chrono::duration<double>(total_end_time - total_start_time).count();
        
        if (!processing_cancelled_) {
            total_batches_ = batch_count;
            processing_progress_ = 1.0f;
            state_ = AppState::READY;
            std::stringstream ss;
            ss << "Complete: " << batch_count << " batches in " << std::fixed << std::setprecision(1)
               << total_time_s << "s (avg " << avg_processing_time_ms_ << "ms/batch)";
            status_message_ = ss.str();
        }

    } catch (const std::exception& e) {
        status_message_ = std::string("Error: ") + e.what();
        state_ = AppState::IDLE;
    }
    // cpu_engine will be automatically cleaned up by unique_ptr
}

// Convert SDK event to our format
dvs::Event convertSdkEvent(const dvsense::Event2D& e) {
    dvs::Event ev;
    ev.x = e.x;
    ev.y = e.y;
    ev.polarity = e.polarity;
    ev.timestamp = e.timestamp;
    return ev;
}

// Update display textures from current batch
void CMaxGUIApp::updateDisplayTextures() {
    std::lock_guard<std::mutex> lock(batches_mutex_);

    int idx = current_batch_index_.load();
    int available_batches = static_cast<int>(batches_.size());
    if (idx < 0 || available_batches == 0) return;

    // Clamp to available batches
    int display_idx = std::min(idx, available_batches - 1);
    const auto& batch = batches_[display_idx];

    // Update raw events texture (create image from events)
    cv::Mat raw_img = cv::Mat::zeros(720, 1280, CV_8UC3);
    if (!batch.events.empty()) {
        // 有事件数据时正常显示
        for (const auto& e : batch.events) {
            if (e.x < 1280 && e.y < 720) {
                cv::Scalar color = (e.polarity > 0) ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255);
                cv::circle(raw_img, cv::Point(e.x, e.y), 2, color, -1);
            }
        }
    } else {
        // 事件数据已被清理，显示提示文本
        cv::putText(raw_img, "Event data cleared (memory opt)", cv::Point(400, 360),
                    cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(200, 200, 200), 2);
        cv::putText(raw_img, ("Events: " + std::to_string(batch.event_count)).c_str(), cv::Point(550, 400),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(150, 150, 150), 1);
    }
    tex_raw_events_.update(raw_img);

    // Update IWE texture - display at 640x360 (medium quality, 4x memory saving vs full 1280x720)
    if (!batch.iwe_image.empty()) {
        cv::Mat iwe_display = batch.iwe_image;  // Already stored at 640x360
        tex_iwe_.update(iwe_display);
    } else {
        // Create placeholder if IWE not available
        cv::Mat placeholder(360, 640, CV_8UC3, cv::Scalar(40, 40, 40));
        cv::putText(placeholder, "IWE not available", cv::Point(220, 180),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(200, 200, 200), 1);
        tex_iwe_.update(placeholder);
    }
    
// Generate X-axis displacement plot (独立显示X轴位移)
    cv::Mat x_disp_plot = cv::Mat::zeros(300, 400, CV_8UC3);
    x_disp_plot.setTo(cv::Scalar(30, 30, 30));
    
    // Draw axes
    cv::line(x_disp_plot, cv::Point(50, 150), cv::Point(380, 150), cv::Scalar(200, 200, 200), 1);  // 中心线
    cv::line(x_disp_plot, cv::Point(50, 20), cv::Point(50, 280), cv::Scalar(200, 200, 200), 1);     // Y轴
    
    // Draw title
    cv::putText(x_disp_plot, "X Displacement (px)", cv::Point(10, 20),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 200, 255), 1);
    
    int total_batches = static_cast<int>(batches_.size());
    if (total_batches > 1) {
        // Find X displacement range
        float min_x = batches_[0].sample.displacement_x;
        float max_x = batches_[0].sample.displacement_x;
        for (int i = 0; i < total_batches; ++i) {
            min_x = std::min(min_x, batches_[i].sample.displacement_x);
            max_x = std::max(max_x, batches_[i].sample.displacement_x);
        }
        // Use symmetric range to properly show positive and negative values
        float max_abs_x = std::max(std::abs(min_x), std::abs(max_x));
        max_abs_x = std::max(max_abs_x, 1.0f);  // Avoid division by zero
        
        // Draw X displacement curve (cyan)
        cv::Point prev_point;
        for (int i = 0; i < total_batches; ++i) {
            float x_disp = batches_[i].sample.displacement_x;
            // Map X coordinate to full time range
            int x = 50 + (i * 330) / total_batches;
            // Map Y coordinate: center line (150) = 0, above = positive (right/up), below = negative (left/down)
            int y = 150 - static_cast<int>((x_disp / max_abs_x) * 120);
            y = std::max(25, std::min(275, y));
            
            if (i > 0) {
                cv::line(x_disp_plot, prev_point, cv::Point(x, y), cv::Scalar(255, 255, 0), 2);
            }
            prev_point = cv::Point(x, y);
            
            // Mark current playback position
            if (i == display_idx) {
                cv::circle(x_disp_plot, cv::Point(x, y), 5, cv::Scalar(0, 255, 255), -1);
                cv::line(x_disp_plot, cv::Point(x, 20), cv::Point(x, 280), cv::Scalar(255, 255, 0), 1);
            }
        }
        
        // Draw direction indicators (+ above, - below center line)
        cv::putText(x_disp_plot, "+", cv::Point(360, 60),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 255, 0), 1);
        cv::putText(x_disp_plot, "-", cv::Point(360, 240),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 0, 255), 1);
        
        // Draw current value
        std::stringstream ss;
        ss << std::fixed << std::setprecision(2) << batch.sample.displacement_x << " px";
        cv::putText(x_disp_plot, ss.str(), cv::Point(280, 35),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 0), 1);
        
        // Draw range info with center line indicator
        std::stringstream range_ss;
        range_ss << "Range: " << std::fixed << std::setprecision(1) << min_x << " to " << max_x << " (center=0)";
        cv::putText(x_disp_plot, range_ss.str(), cv::Point(50, 295),
                    cv::FONT_HERSHEY_SIMPLEX, 0.35, cv::Scalar(200, 200, 200), 1);
    } else {
        cv::putText(x_disp_plot, "Processing...", cv::Point(150, 150),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(200, 200, 200), 1);
    }
    
    tex_x_displacement_.update(x_disp_plot);

    // Generate Y-axis displacement plot (独立显示Y轴位移)
    cv::Mat y_disp_plot = cv::Mat::zeros(300, 400, CV_8UC3);
    y_disp_plot.setTo(cv::Scalar(30, 30, 30));
    
    // Draw axes
    cv::line(y_disp_plot, cv::Point(50, 150), cv::Point(380, 150), cv::Scalar(200, 200, 200), 1);  // 中心线
    cv::line(y_disp_plot, cv::Point(50, 20), cv::Point(50, 280), cv::Scalar(200, 200, 200), 1);     // Y轴
    
    // Draw title
    cv::putText(y_disp_plot, "Y Displacement (px)", cv::Point(10, 20),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 200), 1);
    
    if (total_batches > 1) {
        // Find Y displacement range
        float min_y = batches_[0].sample.displacement_y;
        float max_y = batches_[0].sample.displacement_y;
        for (int i = 0; i < total_batches; ++i) {
            min_y = std::min(min_y, batches_[i].sample.displacement_y);
            max_y = std::max(max_y, batches_[i].sample.displacement_y);
        }
        // Use symmetric range to properly show positive and negative values
        float max_abs_y = std::max(std::abs(min_y), std::abs(max_y));
        max_abs_y = std::max(max_abs_y, 1.0f);  // Avoid division by zero
        
        // Draw Y displacement curve (green)
        cv::Point prev_point;
        for (int i = 0; i < total_batches; ++i) {
            float y_disp = batches_[i].sample.displacement_y;
            // Map X coordinate to full time range
            int x = 50 + (i * 330) / total_batches;
            // Map Y coordinate: center line (150) = 0, above = positive (up), below = negative (down)
            // Formula: y = 150 - (displacement / max_range) * 120
            int y = 150 - static_cast<int>((y_disp / max_abs_y) * 120);
            y = std::max(25, std::min(275, y));
            
            if (i > 0) {
                cv::line(y_disp_plot, prev_point, cv::Point(x, y), cv::Scalar(0, 255, 100), 2);
            }
            prev_point = cv::Point(x, y);
            
            // Mark current playback position
            if (i == display_idx) {
                cv::circle(y_disp_plot, cv::Point(x, y), 5, cv::Scalar(0, 255, 255), -1);
                cv::line(y_disp_plot, cv::Point(x, 20), cv::Point(x, 280), cv::Scalar(255, 255, 0), 1);
            }
        }
        
        // Draw direction indicators (+ above = up, - below = down)
        cv::putText(y_disp_plot, "+ (up)", cv::Point(330, 60),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 0), 1);
        cv::putText(y_disp_plot, "- (down)", cv::Point(320, 240),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 0, 255), 1);
        
        // Draw current value
        std::stringstream ss;
        ss << std::fixed << std::setprecision(2) << batch.sample.displacement_y << " px";
        cv::putText(y_disp_plot, ss.str(), cv::Point(280, 35),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 100), 1);
        
        // Draw range info with center line indicator
        std::stringstream range_ss;
        range_ss << "Range: " << std::fixed << std::setprecision(1) << min_y << " to " << max_y << " (center=0)";
        cv::putText(y_disp_plot, range_ss.str(), cv::Point(50, 295),
                    cv::FONT_HERSHEY_SIMPLEX, 0.35, cv::Scalar(200, 200, 200), 1);
    } else {
        cv::putText(y_disp_plot, "Processing...", cv::Point(150, 150),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(200, 200, 200), 1);
    }
    
    tex_y_displacement_.update(y_disp_plot);
    
    // Generate trajectory plot (总位移路线轨迹 - 2D显示)
    cv::Mat traj_plot = cv::Mat::zeros(300, 400, CV_8UC3);
    traj_plot.setTo(cv::Scalar(30, 30, 30));
    
    // Draw title
    cv::putText(traj_plot, "Trajectory (X vs Y)", cv::Point(10, 20), 
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(200, 200, 255), 1);
    
    if (total_batches > 1) {
        // 找到位移的范围
        float min_x = batches_[0].sample.displacement_x, max_x = batches_[0].sample.displacement_x;
        float min_y = batches_[0].sample.displacement_y, max_y = batches_[0].sample.displacement_y;
        for (int i = 0; i < total_batches; ++i) {
            min_x = std::min(min_x, batches_[i].sample.displacement_x);
            max_x = std::max(max_x, batches_[i].sample.displacement_x);
            min_y = std::min(min_y, batches_[i].sample.displacement_y);
            max_y = std::max(max_y, batches_[i].sample.displacement_y);
        }
        float range_x = std::max(1.0f, max_x - min_x);
        float range_y = std::max(1.0f, max_y - min_y);
        float range = std::max(range_x, range_y);  // 使用最大范围保持比例
        
        float center_x = (min_x + max_x) / 2;
        float center_y = (min_y + max_y) / 2;
        
        // Draw coordinate axes
        int center_px = 200 + static_cast<int>(-center_x * 150 / range);
        int center_py = 150 - static_cast<int>(-center_y * 100 / range);
        center_px = std::max(30, std::min(370, center_px));
        center_py = std::max(30, std::min(270, center_py));
        cv::line(traj_plot, cv::Point(center_px, 30), cv::Point(center_px, 270), cv::Scalar(80, 80, 80), 1);
        cv::line(traj_plot, cv::Point(30, center_py), cv::Point(370, center_py), cv::Scalar(80, 80, 80), 1);
        
        // Draw FULL trajectory (all batches)
        cv::Point prev_point;
        for (int i = 0; i < total_batches; ++i) {
            float dx = batches_[i].sample.displacement_x;
            float dy = batches_[i].sample.displacement_y;
            
            int x = 200 + static_cast<int>((dx - center_x) * 150 / range);
            int y = 150 - static_cast<int>((dy - center_y) * 100 / range);
            
            x = std::max(30, std::min(370, x));
            y = std::max(30, std::min(270, y));
            
            if (i > 0) {
                // 已经过的路径用浅红色
                cv::line(traj_plot, prev_point, cv::Point(x, y), cv::Scalar(180, 80, 80), 2);
            }
            prev_point = cv::Point(x, y);
            
            // Mark current position with bright colors
            if (i == display_idx) {
                cv::circle(traj_plot, cv::Point(x, y), 6, cv::Scalar(0, 255, 255), -1);
                cv::circle(traj_plot, cv::Point(x, y), 8, cv::Scalar(255, 255, 0), 2);
                // 绘制当前位置指示线
                cv::line(traj_plot, cv::Point(x, 30), cv::Point(x, 270), cv::Scalar(100, 100, 100), 1, cv::LINE_AA);
                cv::line(traj_plot, cv::Point(30, y), cv::Point(370, y), cv::Scalar(100, 100, 100), 1, cv::LINE_AA);
            }
        }
        
        // Mark start point (green) and end point (red)
        float first_dx = batches_[0].sample.displacement_x;
        float first_dy = batches_[0].sample.displacement_y;
        int first_x = 200 + static_cast<int>((first_dx - center_x) * 150 / range);
        int first_y = 150 - static_cast<int>((first_dy - center_y) * 100 / range);
        first_x = std::max(30, std::min(370, first_x));
        first_y = std::max(30, std::min(270, first_y));
        cv::circle(traj_plot, cv::Point(first_x, first_y), 4, cv::Scalar(0, 255, 0), -1);  // Start: green
        
        float last_dx = batches_[total_batches-1].sample.displacement_x;
        float last_dy = batches_[total_batches-1].sample.displacement_y;
        int last_x = 200 + static_cast<int>((last_dx - center_x) * 150 / range);
        int last_y = 150 - static_cast<int>((last_dy - center_y) * 100 / range);
        last_x = std::max(30, std::min(370, last_x));
        last_y = std::max(30, std::min(270, last_y));
        cv::circle(traj_plot, cv::Point(last_x, last_y), 4, cv::Scalar(0, 0, 255), -1);  // End: red
        
        // Draw axis labels
        cv::putText(traj_plot, "X", cv::Point(370, center_py - 5),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(200, 200, 200), 1);
        cv::putText(traj_plot, "Y", cv::Point(center_px + 5, 35),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(200, 200, 200), 1);
        
        // Draw current position text
        std::stringstream ss;
        ss << std::fixed << std::setprecision(2);
        ss << "X:" << batch.sample.displacement_x << "px Y:" << batch.sample.displacement_y << "px";
        cv::putText(traj_plot, ss.str(), cv::Point(10, 35),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 0), 1);
    } else {
        cv::putText(traj_plot, "Processing...", cv::Point(150, 150), 
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(200, 200, 200), 1);
    }
    
    tex_trajectory_.update(traj_plot);
}

// Play next frame
void CMaxGUIApp::playNextFrame() {
    if (state_ != AppState::PLAYING) return;
    
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration<float>(now - last_frame_time_).count();
    float frame_time = 1.0f / params_.playback_fps / playback_speed_;
    
    if (elapsed >= frame_time) {
        last_frame_time_ = now;
        
        int idx = current_batch_index_.load();
        int total = total_batches_.load();
        
        if (idx < total - 1) {
            current_batch_index_ = idx + 1;
        } else if (loop_playback_) {
            current_batch_index_ = 0;
        } else {
            state_ = AppState::READY;
        }
        
        updateDisplayTextures();
    }
}

// Render main UI
void CMaxGUIApp::renderUI() {
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    
    // Main menu bar
    if (ImGui::BeginMainMenuBar()) {
        renderMenuBar();
        ImGui::EndMainMenuBar();
    }
    
    // Render toolbar
    renderToolbar();
    
    // Render main display areas
    renderMainDisplay();
    
    // Render playback bar
    renderPlaybackBar();
    
    // Render status bar
    renderStatusBar();
    
    // Render params window if visible
    if (show_params_window_) {
        renderParamsWindow();
    }
    
    ImGui::Render();
}

// Menu bar
void CMaxGUIApp::renderMenuBar() {
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Open", "Ctrl+O")) {
            openFileDialog();
        }
        if (ImGui::MenuItem("Save Results", "Ctrl+S", false, state_ == AppState::READY || state_ == AppState::PLAYING)) {
            saveResultsDialog();
        }
        if (ImGui::MenuItem("Load Results", "Ctrl+L")) {
            loadResultsDialog();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Export CSV")) {
            exportToCSV();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Alt+F4")) {
            ::PostQuitMessage(0);
        }
        ImGui::EndMenu();
    }
    
    if (ImGui::BeginMenu("Tools")) {
        if (ImGui::MenuItem("Parameters")) {
            show_params_window_ = true;
        }
        ImGui::EndMenu();
    }
    
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("About")) {
            ImGui::OpenPopup("About");
        }
        ImGui::EndMenu();
    }
    
    // About popup
    if (ImGui::BeginPopupModal("About", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("CMaxTracker GUI v1.0");
        ImGui::Separator();
        ImGui::Text("Event-based motion analysis using Contrast Maximization");
        ImGui::Text("Built with Dear ImGui and OpenGL");
        ImGui::Separator();
        if (ImGui::Button("OK")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// Toolbar
void CMaxGUIApp::renderToolbar() {
    ImVec2 display_size = ImGui::GetIO().DisplaySize;
    float menu_height = ImGui::GetFrameHeight();
    float toolbar_height = 38;
    
    ImGui::SetNextWindowPos(ImVec2(0, menu_height));
    ImGui::SetNextWindowSize(ImVec2(display_size.x, toolbar_height));
    
    ImGui::Begin("Toolbar", nullptr, 
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | 
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings);
    
    // File section
    if (ImGui::Button("Open File")) {
        openFileDialog();
    }
    ImGui::SameLine();
    
    // Playback controls
    bool is_playing = (state_ == AppState::PLAYING);
    bool is_ready = (state_ == AppState::READY || state_ == AppState::PLAYING);
    
    if (ImGui::Button(is_playing ? "Pause" : "Play")) {
        if (is_ready) {
            if (is_playing) {
                state_ = AppState::READY;
            } else {
                state_ = AppState::PLAYING;
                last_frame_time_ = std::chrono::steady_clock::now();
            }
        }
    }
    ImGui::SameLine();
    
    if (ImGui::Button("Stop")) {
        state_ = AppState::READY;
        current_batch_index_ = 0;
    }
    ImGui::SameLine();
    
    ImGui::Dummy(ImVec2(20, 0));
    ImGui::SameLine();
    
    // Speed control
    ImGui::Text("Speed:");
    ImGui::SameLine();
    ImGui::PushItemWidth(100);
    const char* speed_items[] = { "0.5x", "1.0x", "2.0x", "5.0x", "10.0x" };
    int speed_idx = 1;
    if (playback_speed_ == 0.5f) speed_idx = 0;
    else if (playback_speed_ == 2.0f) speed_idx = 2;
    else if (playback_speed_ == 5.0f) speed_idx = 3;
    else if (playback_speed_ == 10.0f) speed_idx = 4;
    
    if (ImGui::Combo("##speed", &speed_idx, speed_items, IM_ARRAYSIZE(speed_items))) {
        switch (speed_idx) {
            case 0: playback_speed_ = 0.5f; break;
            case 1: playback_speed_ = 1.0f; break;
            case 2: playback_speed_ = 2.0f; break;
            case 3: playback_speed_ = 5.0f; break;
            case 4: playback_speed_ = 10.0f; break;
        }
    }
    ImGui::PopItemWidth();
    ImGui::SameLine();
    
    ImGui::Dummy(ImVec2(20, 0));
    ImGui::SameLine();
    
    // Loop toggle
    ImGui::Checkbox("Loop", &loop_playback_);
    ImGui::SameLine();
    
    ImGui::Dummy(ImVec2(20, 0));
    ImGui::SameLine();
    
    // Parameters button
    if (ImGui::Button("Parameters")) {
        show_params_window_ = true;
    }
    ImGui::SameLine();
    
    // Export button
    if (ImGui::Button("Export")) {
        exportToCSV();
    }
    
    ImGui::End();
}

// Main display area with 5 viewports
void CMaxGUIApp::renderMainDisplay() {
    ImVec2 display_size = ImGui::GetIO().DisplaySize;
    float menu_height = ImGui::GetFrameHeight();
    float toolbar_height = 38;
    float playback_height = 55;
    float status_height = 28;
    float gap = 4;
    
    // Calculate from bottom up to ensure status bar is visible
    float bottom_y = display_size.y - status_height;
    float playback_y = bottom_y - playback_height;
    float display_bottom_y = playback_y - gap;
    
    float top_y = menu_height + toolbar_height + gap;
    float display_height = display_bottom_y - top_y;
    
    // 5画面布局: 2x2 + 中间
    float half_width = (display_size.x - gap * 4) / 3.0f;  // 3列布局
    float row1_height = (display_height - gap * 3) / 2.0f;  // 2行
    float row2_height = row1_height;
    
    // 第1行: 原画面 | 轨迹 | 处理后画面
    // 第2行: X轴位移 | (空/可扩展) | Y轴位移
    
    // 1. 原画面 (Top Left)
    ImGui::SetNextWindowPos(ImVec2(gap, top_y));
    ImGui::SetNextWindowSize(ImVec2(half_width, row1_height));
    ImGui::Begin("1. Raw Events", nullptr, ImGuiWindowFlags_NoSavedSettings);
    if (tex_raw_events_.id != 0) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Image((ImTextureID)(intptr_t)tex_raw_events_.id, avail);
    } else {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetWindowPos();
        draw_list->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), IM_COL32(30, 30, 30, 255));
        ImVec2 text_pos = ImVec2(pos.x + (avail.x - 60) / 2, pos.y + (avail.y - 20) / 2);
        draw_list->AddText(text_pos, IM_COL32(200, 200, 200, 255), "No data");
    }
    ImGui::End();
    
    // 3. 总位移轨迹 (Top Center)
    ImGui::SetNextWindowPos(ImVec2(gap * 2 + half_width, top_y));
    ImGui::SetNextWindowSize(ImVec2(half_width, row1_height));
    ImGui::Begin("3. Trajectory", nullptr, ImGuiWindowFlags_NoSavedSettings);
    if (tex_trajectory_.id != 0) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Image((ImTextureID)(intptr_t)tex_trajectory_.id, avail);
    } else {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetWindowPos();
        draw_list->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), IM_COL32(30, 30, 30, 255));
        ImVec2 text_pos = ImVec2(pos.x + (avail.x - 60) / 2, pos.y + (avail.y - 20) / 2);
        draw_list->AddText(text_pos, IM_COL32(200, 200, 200, 255), "No data");
    }
    ImGui::End();
    
    // 2. 处理后的画面 (Top Right)
    ImGui::SetNextWindowPos(ImVec2(gap * 3 + half_width * 2, top_y));
    ImGui::SetNextWindowSize(ImVec2(half_width, row1_height));
    ImGui::Begin("2. Processed IWE", nullptr, ImGuiWindowFlags_NoSavedSettings);
    if (tex_iwe_.id != 0) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Image((ImTextureID)(intptr_t)tex_iwe_.id, avail);
    } else {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetWindowPos();
        draw_list->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), IM_COL32(30, 30, 30, 255));
        ImVec2 text_pos = ImVec2(pos.x + (avail.x - 60) / 2, pos.y + (avail.y - 20) / 2);
        draw_list->AddText(text_pos, IM_COL32(200, 200, 200, 255), "No data");
    }
    ImGui::End();
    
    // 4. X轴位移 (Bottom Left)
    ImGui::SetNextWindowPos(ImVec2(gap, top_y + row1_height + gap));
    ImGui::SetNextWindowSize(ImVec2(half_width, row2_height));
    ImGui::Begin("4. X Displacement", nullptr, ImGuiWindowFlags_NoSavedSettings);
    if (tex_x_displacement_.id != 0) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Image((ImTextureID)(intptr_t)tex_x_displacement_.id, avail);
    } else {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetWindowPos();
        draw_list->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), IM_COL32(30, 30, 30, 255));
        ImVec2 text_pos = ImVec2(pos.x + (avail.x - 60) / 2, pos.y + (avail.y - 20) / 2);
        draw_list->AddText(text_pos, IM_COL32(200, 200, 200, 255), "No data");
    }
    ImGui::End();
    
    // 5. Y轴位移 (Bottom Right)
    ImGui::SetNextWindowPos(ImVec2(gap * 3 + half_width * 2, top_y + row1_height + gap));
    ImGui::SetNextWindowSize(ImVec2(half_width, row2_height));
    ImGui::Begin("5. Y Displacement", nullptr, ImGuiWindowFlags_NoSavedSettings);
    if (tex_y_displacement_.id != 0) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::Image((ImTextureID)(intptr_t)tex_y_displacement_.id, avail);
    } else {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetWindowPos();
        draw_list->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y), IM_COL32(30, 30, 30, 255));
        ImVec2 text_pos = ImVec2(pos.x + (avail.x - 60) / 2, pos.y + (avail.y - 20) / 2);
        draw_list->AddText(text_pos, IM_COL32(200, 200, 200, 255), "No data");
    }
    ImGui::End();
}

// Playback bar
void CMaxGUIApp::renderPlaybackBar() {
    ImVec2 display_size = ImGui::GetIO().DisplaySize;
    float playback_height = 55;
    float status_height = 28;
    float gap = 4;
    
    float playback_y = display_size.y - status_height - playback_height;
    
    ImGui::SetNextWindowPos(ImVec2(0, playback_y));
    ImGui::SetNextWindowSize(ImVec2(display_size.x, playback_height));
    
    ImGui::Begin("Playback", nullptr, 
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | 
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    
    int current = current_batch_index_.load();
    int total = total_batches_.load();
    
    // Current time display
    float time_s = 0.0f;
    {
        std::lock_guard<std::mutex> lock(batches_mutex_);
        if (current >= 0 && current < (int)batches_.size()) {
            time_s = batches_[current].time_s;
        }
    }
    
    int mins = static_cast<int>(time_s) / 60;
    int secs = static_cast<int>(time_s) % 60;
    int ms = static_cast<int>((time_s - static_cast<int>(time_s)) * 1000);
    
    char time_str[32];
    sprintf_s(time_str, sizeof(time_str), "%02d:%02d.%03d", mins, secs, ms);
    
    ImGui::Text("Time: %s", time_str);
    ImGui::SameLine();
    ImGui::Dummy(ImVec2(20, 0));
    ImGui::SameLine();
    
    // Progress slider
    ImVec2 pb_display_size = ImGui::GetIO().DisplaySize;
    ImGui::PushItemWidth(pb_display_size.x - 320);
    if (ImGui::SliderInt("##progress", &current, 0, total > 0 ? total - 1 : 0, "")) {
        current_batch_index_ = current;
        updateDisplayTextures();
    }
    ImGui::PopItemWidth();
    ImGui::SameLine();
    
    // Batch info
    ImGui::Text("Batch: %d / %d", current + 1, total);
    
    ImGui::End();
}

// Status bar
void CMaxGUIApp::renderStatusBar() {
    ImVec2 display_size = ImGui::GetIO().DisplaySize;
    float status_height = 28;

    ImGui::SetNextWindowPos(ImVec2(0, display_size.y - status_height));
    ImGui::SetNextWindowSize(ImVec2(display_size.x, status_height));

    ImGui::Begin("Status", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    // Left: status message
    ImGui::Text("%s", status_message_.c_str());

    // Progress bar for processing
    if (state_ == AppState::PROCESSING) {
        ImGui::SameLine();
        ImGui::ProgressBar(processing_progress_, ImVec2(200, 0));
    }

    // Engine type indicator
    ImGui::SameLine(350);
    const char* engine_label = (engine_type_ == EngineType::GPU_OPENCL) ? "GPU" :
                               (engine_type_ == EngineType::OPTIMIZATION_CERES) ? "Opt" : "CPU";
    ImVec4 engine_color = (engine_type_ == EngineType::GPU_OPENCL && gpu_available_) ? ImVec4(0, 1, 0, 1) :
                          (engine_type_ == EngineType::OPTIMIZATION_CERES) ? ImVec4(0, 0.7f, 1, 1) :
                          ImVec4(1, 1, 1, 1);
    ImGui::TextColored(engine_color, "Engine: %s", engine_label);
    
    // Processing mode indicator
    ImGui::SameLine(450);
    const char* mode_label = (processing_mode_ == ProcessingMode::MODE1_DEFAULT) ? "M1" : "M2";
    ImVec4 mode_color = (processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION) ? 
                        ImVec4(1, 0.5f, 0, 1) : ImVec4(0.7f, 0.7f, 0.7f, 1);
    ImGui::TextColored(mode_color, "Mode: %s", mode_label);

    // Right: file info
    float text_width = ImGui::CalcTextSize("File: filename.raw").x;
    ImGui::SameLine(display_size.x - text_width - 20);
    
    if (!current_file_path_.empty()) {
        size_t pos = current_file_path_.find_last_of("/\\");
        std::string filename = (pos != std::string::npos) ? 
            current_file_path_.substr(pos + 1) : current_file_path_;
        ImGui::Text("File: %s", filename.c_str());
    }
    
    ImGui::End();
}

// Parameters window
void CMaxGUIApp::renderParamsWindow() {
    ImGui::Begin("Parameters", &show_params_window_);
    
    ImGui::Text("Engine Selection");
    ImGui::Separator();
    
#ifdef USE_CUDA
    const char* engine_names[] = { "CPU (Original)", "GPU (OpenCL)", "Optimization (Gradient)", "GPU (CUDA - NVIDIA RTX 3050)" };
#else
    const char* engine_names[] = { "CPU (Original)", "GPU (OpenCL)", "Optimization (Gradient)" };
#endif
    int engine_idx = static_cast<int>(engine_type_);
    if (ImGui::Combo("Engine", &engine_idx, engine_names, IM_ARRAYSIZE(engine_names))) {
        engine_type_ = static_cast<EngineType>(engine_idx);
    }

    if (engine_type_ == EngineType::GPU_OPENCL) {
        if (gpu_available_) {
            ImGui::TextColored(ImVec4(0, 1, 0, 1), "GPU Ready");
        } else {
            ImGui::TextColored(ImVec4(1, 0, 0, 1), "GPU Not Available - Will use CPU fallback");
        }
    }
#ifdef USE_CUDA
    else if (engine_type_ == EngineType::GPU_CUDA) {
        if (gpu_available_) {
            ImGui::TextColored(ImVec4(0, 1, 0, 1), "CUDA GPU Ready (RTX 3050)");
            if (engine_cuda_) {
                ImGui::Text("Last kernel: %.2f ms", engine_cuda_->getLastKernelTime());
                ImGui::Text("Total GPU time: %.2f ms", engine_cuda_->getTotalGPUTime());
            }
        } else {
            ImGui::TextColored(ImVec4(1, 0, 0, 1), "CUDA Not Available - Install CUDA Toolkit");
        }
    }
#endif
    
    ImGui::Separator();
    
    // 处理模式选择
    ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "Processing Mode");
    ImGui::Separator();
    
    const char* mode_names[] = { "Mode 1: Default (Fast)", "Mode 2: High Precision (Slow)" };
    int mode_idx = (processing_mode_ == ProcessingMode::MODE1_DEFAULT) ? 0 : 1;
    if (ImGui::Combo("Mode", &mode_idx, mode_names, IM_ARRAYSIZE(mode_names))) {
        processing_mode_ = (mode_idx == 0) ? ProcessingMode::MODE1_DEFAULT : ProcessingMode::MODE2_HIGH_PRECISION;
        params_.applyMode(processing_mode_);
        ImGui::TextColored(ImVec4(0, 1, 0, 1), "Mode changed! Click 'Apply & Reprocess' to use new settings");
    }
    
    if (processing_mode_ == ProcessingMode::MODE1_DEFAULT) {
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "Mode 1: Grid 4x4 + 2x2, Fast processing");
    } else {
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "Mode 2: 3-Level Grid (400+625+400 points)");
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "  Level 1: 20x20 coarse search");
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "  Level 2: 25x25 medium search");
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "  Level 3: 20x20 fine search + subpixel");
    }
    
    ImGui::Separator();
    
    ImGui::Text("Velocity Search Range");
    ImGui::Separator();
    
    ImGui::InputFloat("Vx Min", &params_.vx_min);
    ImGui::InputFloat("Vx Max", &params_.vx_max);
    ImGui::InputFloat("Vy Min", &params_.vy_min);
    ImGui::InputFloat("Vy Max", &params_.vy_max);
    
    // 模式2显示三层网格配置
    if (processing_mode_ == ProcessingMode::MODE2_HIGH_PRECISION) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "Mode 2: Multi-Level Grid Settings");
        ImGui::Separator();
        ImGui::InputFloat("L1 Coarse Range", &params_.multi_level.coarse_range);
        ImGui::InputInt("L1 Coarse Steps", &params_.multi_level.coarse_steps);
        ImGui::InputFloat("L2 Medium Range", &params_.multi_level.medium_range);
        ImGui::InputInt("L2 Medium Steps", &params_.multi_level.medium_steps);
        ImGui::InputFloat("L3 Fine Range", &params_.multi_level.fine_range);
        ImGui::InputInt("L3 Fine Steps", &params_.multi_level.fine_steps);
        ImGui::Checkbox("Enable Subpixel Interpolation", &params_.multi_level.enable_subpixel);
    }
    
    ImGui::Separator();
    
    ImGui::Text("Processing");
    ImGui::Separator();
    
    int batch_time = static_cast<int>(params_.batch_time_us);
    ImGui::InputInt("Batch Time (us)", &batch_time);
    params_.batch_time_us = static_cast<uint64_t>(batch_time);
    
    ImGui::InputFloat("Scale Factor (set to 1.0)", &params_.scale_um_per_px);
    ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "Keep at 1.0 to output pixels");
    
    ImGui::InputInt("Playback FPS", &params_.playback_fps);

    ImGui::Separator();

    ImGui::Text("Speed Optimization (for Gradient Engine)");
    ImGui::Separator();

    ImGui::Checkbox("Fast Mode (Downsample IWE)", &params_.fast_mode);
    if (params_.fast_mode) {
        ImGui::InputInt("Downsample Factor", &params_.iwe_downsample);
        if (params_.iwe_downsample < 1) params_.iwe_downsample = 1;
        if (params_.iwe_downsample > 8) params_.iwe_downsample = 8;
        ImGui::Text("IWE size: %dx%d", W_ / params_.iwe_downsample, H_ / params_.iwe_downsample);
    }

    ImGui::InputInt("Max Events/Batch (0=unlimited)", &params_.max_events_per_batch);
    if (params_.max_events_per_batch < 0) params_.max_events_per_batch = 0;
    if (params_.max_events_per_batch > 10000) params_.max_events_per_batch = 10000;

    ImGui::Separator();
    
    ImGui::Text("Velocity Smoothing (Anti-Jump)");
    ImGui::Separator();
    
    ImGui::Checkbox("Enable Velocity Filter", &params_.enable_velocity_filter);
    if (params_.enable_velocity_filter) {
        ImGui::SliderFloat("Filter Alpha", &params_.filter_alpha, 0.05f, 0.8f);
        ImGui::Text("Low=smooth but laggy, High=responsive but noisy");
        if (filtered_vx_ != 0 || filtered_vy_ != 0) {
            ImGui::Text("Current filtered: vx=%.1f, vy=%.1f", filtered_vx_, filtered_vy_);
        }
    }

    ImGui::Separator();
    
    ImGui::Text("Display Options");
    ImGui::Separator();
    
    ImGui::Checkbox("Show Processed Only", &params_.show_processed_only);
    ImGui::TextColored(ImVec4(0.8f, 0.8f, 0.8f, 1.0f), 
        "When enabled, only show valid processed regions in IWE");
    
    ImGui::Separator();

    if (ImGui::Button("Apply & Reprocess")) {
        if (!current_file_path_.empty()) {
            startProcessing();
        }
    }
    
    ImGui::End();
}

// Main run loop
void CMaxGUIApp::run() {
    bool running = true;
    
    // Setup initial layout (simplified - in production use ImGuiDockBuilder)
    
    while (running) {
        // Process Windows messages
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT) {
                running = false;
            }
        }
        
        if (!running) break;
        
        // Handle playback
        if (state_ == AppState::PLAYING) {
            playNextFrame();
        }
        
        // Get current display size (handles window resize)
        ImVec2 display_size = ImGui::GetIO().DisplaySize;
        
        // Render
        renderUI();
        
        // GL render
        glViewport(0, 0, (int)display_size.x, (int)display_size.y);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
        
        // Swap buffers
        ::SwapBuffers(hdc_);
        
        // Cap framerate
        std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60fps
    }
}

// 保存结果文件格式 (.cmax)
// 文件头: "CMAX" + 版本(4字节) + 批次数量(4字节)
// 每个批次: 元数据 + IWE 图像数据
#pragma pack(push, 1)
struct CMaxFileHeader {
    char magic[4] = {'C', 'M', 'A', 'X'};
    uint32_t version = 1;
    uint32_t batch_count = 0;
    int32_t iwe_width = 640;
    int32_t iwe_height = 360;
    char reserved[48] = {};  // 保留空间用于未来扩展
};

struct CMaxBatchHeader {
    uint64_t timestamp;
    float time_s;
    int32_t event_count;
    int32_t batch_index;
    float vx_pps;
    float vy_pps;
    float variance;
    uint32_t valid;  // 0 or 1
    float speed_pps;
    float displacement_x_px;  // Displacement in pixels for external calibration
    float displacement_y_px;  // Displacement in pixels for external calibration
    char reserved[16] = {};
};
#pragma pack(pop)

void CMaxGUIApp::saveResultsDialog() {
    char filename[MAX_PATH] = "";
    
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = "CMax Results (*.cmax)\0*.cmax\0All Files\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "cmax";
    
    // 生成默认文件名
    if (!current_file_path_.empty()) {
        std::string default_name = current_file_path_;
        size_t pos = default_name.find_last_of(".\\/");
        if (pos != std::string::npos && default_name[pos] == '.') {
            default_name = default_name.substr(0, pos) + ".cmax";
        } else {
            default_name += ".cmax";
        }
        strncpy_s(filename, MAX_PATH, default_name.c_str(), _TRUNCATE);
    }
    
    if (GetSaveFileNameA(&ofn)) {
        if (saveResults(filename)) {
            status_message_ = std::string("Results saved: ") + filename;
        } else {
            status_message_ = std::string("Error saving results: ") + filename;
        }
    }
}

void CMaxGUIApp::loadResultsDialog() {
    char filename[MAX_PATH] = "";
    
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = "CMax Results (*.cmax)\0*.cmax\0All Files\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST;
    
    if (GetOpenFileNameA(&ofn)) {
        if (loadResults(filename)) {
            status_message_ = std::string("Results loaded: ") + filename;
        } else {
            status_message_ = std::string("Error loading results: ") + filename;
        }
    }
}

bool CMaxGUIApp::saveResults(const std::string& filepath) {
    std::lock_guard<std::mutex> lock(batches_mutex_);
    
    if (batches_.empty()) {
        return false;
    }
    
    FILE* fp = nullptr;
    errno_t err = fopen_s(&fp, filepath.c_str(), "wb");
    if (err != 0 || !fp) {
        return false;
    }
    
    // 写入文件头
    CMaxFileHeader header;
    header.batch_count = static_cast<uint32_t>(batches_.size());
    if (!batches_.empty() && !batches_[0].iwe_image.empty()) {
        header.iwe_width = batches_[0].iwe_image.cols;
        header.iwe_height = batches_[0].iwe_image.rows;
    }
    fwrite(&header, sizeof(header), 1, fp);
    
    // 写入每个批次
    for (const auto& batch : batches_) {
        CMaxBatchHeader bh;
        bh.timestamp = batch.timestamp;
        bh.time_s = batch.time_s;
        bh.event_count = batch.event_count;
        bh.batch_index = batch.batch_index;
        bh.vx_pps = batch.motion.vx_pps;
        bh.vy_pps = batch.motion.vy_pps;
        bh.variance = batch.motion.variance;
        bh.valid = batch.motion.valid ? 1 : 0;
        bh.speed_pps = batch.sample.speed_pps;
        bh.displacement_x_px = batch.sample.displacement_x;
        bh.displacement_y_px = batch.sample.displacement_y;
        
        fwrite(&bh, sizeof(bh), 1, fp);
        
        // 写入 IWE 图像数据 (BGR 格式)
        if (!batch.iwe_image.empty() && batch.iwe_image.type() == CV_8UC3) {
            fwrite(batch.iwe_image.data, 1, 
                   batch.iwe_image.total() * batch.iwe_image.elemSize(), fp);
        } else {
            // 写入空图像占位符
            std::vector<uint8_t> empty_data(header.iwe_width * header.iwe_height * 3, 0);
            fwrite(empty_data.data(), 1, empty_data.size(), fp);
        }
    }
    
    fclose(fp);
    return true;
}

bool CMaxGUIApp::loadResults(const std::string& filepath) {
    FILE* fp = nullptr;
    errno_t err = fopen_s(&fp, filepath.c_str(), "rb");
    if (err != 0 || !fp) {
        return false;
    }
    
    // 读取文件头
    CMaxFileHeader header;
    if (fread(&header, sizeof(header), 1, fp) != 1) {
        fclose(fp);
        return false;
    }
    
    // 验证魔数
    if (header.magic[0] != 'C' || header.magic[1] != 'M' || 
        header.magic[2] != 'A' || header.magic[3] != 'X') {
        fclose(fp);
        return false;
    }
    
    // 清空现有数据
    {
        std::lock_guard<std::mutex> lock(batches_mutex_);
        batches_.clear();
        batches_.reserve(header.batch_count);
    }
    
    // 读取每个批次
    for (uint32_t i = 0; i < header.batch_count; i++) {
        CMaxBatchHeader bh;
        if (fread(&bh, sizeof(bh), 1, fp) != 1) break;
        
        ProcessedBatch batch;
        batch.timestamp = bh.timestamp;
        batch.time_s = bh.time_s;
        batch.event_count = bh.event_count;
        batch.batch_index = bh.batch_index;
        batch.motion.vx_pps = bh.vx_pps;
        batch.motion.vy_pps = bh.vy_pps;
        batch.motion.variance = bh.variance;
        batch.motion.valid = (bh.valid != 0);
        batch.motion.timestamp = bh.timestamp;
        batch.sample.speed_pps = bh.speed_pps;
        batch.sample.displacement_x = bh.displacement_x_px;
        batch.sample.displacement_y = bh.displacement_y_px;
        batch.sample.timestamp_us = bh.timestamp;
        batch.sample.time_s = bh.time_s;
        batch.sample.vx_pps = bh.vx_pps;
        batch.sample.vy_pps = bh.vy_pps;
        batch.sample.variance = bh.variance;
        batch.sample.event_count = bh.event_count;
        
        // 读取 IWE 图像
        int iwe_size = header.iwe_width * header.iwe_height * 3;
        batch.iwe_image = cv::Mat(header.iwe_height, header.iwe_width, CV_8UC3);
        if (fread(batch.iwe_image.data, 1, iwe_size, fp) != iwe_size) {
            batch.iwe_image = cv::Mat();  // 读取失败则清空
        }
        
        {
            std::lock_guard<std::mutex> lock(batches_mutex_);
            batches_.push_back(std::move(batch));
        }
    }
    
    fclose(fp);
    
    // 更新状态
    current_file_path_ = filepath;
    total_batches_ = static_cast<int>(batches_.size());
    current_batch_index_ = 0;
    state_ = AppState::READY;
    
    // 更新显示
    updateDisplayTextures();
    
    return true;
}

void CMaxGUIApp::exportToCSV() {
    std::lock_guard<std::mutex> lock(batches_mutex_);
    
    if (batches_.empty()) {
        status_message_ = "No data to export";
        return;
    }
    
    char filename[MAX_PATH] = "";
    
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = "CSV Files (*.csv)\0*.csv\0All Files\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "csv";
    
    if (GetSaveFileNameA(&ofn)) {
        FILE* fp = nullptr;
        errno_t err = fopen_s(&fp, filename, "w");
        if (err == 0 && fp) {
            // CSV header - displacement in pixels for external calibration
            fprintf(fp, "batch_index,timestamp_us,time_s,vx_pps,vy_pps,speed_pps,variance,valid,"
                       "displacement_x_px,displacement_y_px,event_count\n");
            
            // 写入数据
            for (const auto& batch : batches_) {
                fprintf(fp, "%d,%llu,%.6f,%.4f,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%d\n",
                    batch.batch_index,
                    batch.timestamp,
                    batch.time_s,
                    batch.motion.vx_pps,
                    batch.motion.vy_pps,
                    batch.sample.speed_pps,
                    batch.motion.variance,
                    batch.motion.valid ? 1 : 0,
                    batch.sample.displacement_x,
                    batch.sample.displacement_y,
                    batch.event_count
                );
            }
            
            fclose(fp);
            status_message_ = std::string("CSV exported: ") + filename;
        } else {
            status_message_ = std::string("Error exporting CSV: ") + filename;
        }
    }
}

// Main entry point
int main(int argc, char** argv) {
    // Create and run application
    std::cout << "Starting CMaxTracker GUI...\n";
    
    CMaxGUIApp app;
    
    if (!app.initialize(1400, 900, "CMaxTracker GUI")) {
        std::cerr << "Failed to initialize application\n";
        std::cout << "Press Enter to exit...\n";
        std::cin.get();
        return -1;
    }
    
    std::cout << "Running application...\n";
    app.run();
    
    std::cout << "Application exited\n";
    return 0;
}
