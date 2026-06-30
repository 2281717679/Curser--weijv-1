#pragma once

#ifdef USE_CUDA

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <vector>
#include <cuda_runtime.h>

namespace cmax {

// Event structure for CUDA (must match definition in .cu file)
struct CudaEvent {
    uint16_t x, y;
    int8_t polarity;
    uint64_t timestamp;
};

/**
 * CUDA-accelerated Contrast Maximization Engine
 * 
 * Uses NVIDIA GPU to parallelize IWE generation and variance computation
 * Expected speedup: 10-50x vs CPU on RTX 3050
 */
class CMaxEngineCUDA {
public:
    CMaxEngineCUDA(int img_width, int img_height,
                   float vx_min = -200.0f, float vx_max = 200.0f,
                   float vy_min = -50.0f, float vy_max = 50.0f,
                   int coarse_steps = 4, int fine_steps = 2);
    
    ~CMaxEngineCUDA();
    
    // Initialize CUDA device and allocate memory
    bool initialize();
    
    // Check if CUDA is available and working
    bool isAvailable() const { return initialized_; }
    
    // Get GPU info
    void printGPUInfo();
    
    // Process events using GPU
    dvs::MotionEstimate estimate(const std::vector<dvs::Event>& events);
    
    // Get last IWE results
    void getLastIWE(cv::Mat& out) const;
    void getLastIWEColor(cv::Mat& out, int colormap = cv::COLORMAP_JET) const;
    
    // Configuration
    void setSearchRange(float vx_min, float vx_max,
                        float vy_min, float vy_max);
    void setGridSteps(int coarse_steps, int fine_steps);
    void setVarianceThreshold(float threshold);
    void reset();
    
    // Performance metrics
    float getLastKernelTime() const { return last_kernel_time_ms_; }
    float getTotalGPUTime() const { return total_gpu_time_ms_; }

private:
    // Image dimensions
    int W_, H_;
    
    // Search parameters
    float vx_min_, vx_max_, vy_min_, vy_max_;
    int coarse_steps_, fine_steps_;
    float variance_threshold_;
    
    // CUDA device properties
    int device_id_;
    cudaDeviceProp device_prop_;
    
    // Device memory
    float* d_iwe_buffer_;        // IWE image on GPU
    CudaEvent* d_events_buffer_; // Events on GPU
    float* d_variance_buffer_;   // Variance results
    int max_events_capacity_;
    
    // Host memory for results
    cv::Mat last_iwe_;
    float last_vx_, last_vy_;
    bool has_last_estimate_;
    
    // Performance tracking
    float last_kernel_time_ms_;
    float total_gpu_time_ms_;
    cudaEvent_t start_event_, stop_event_;
    
    // State
    bool initialized_;
    
    // CUDA kernels
    void launchGenerateIWEKernel(const std::vector<dvs::Event>& events,
                                  float vx, float vy,
                                  float* d_iwe);
    
    float computeVarianceGPU(float* d_iwe);
    
    // Grid search on GPU
    void coarseSearchGPU(const std::vector<dvs::Event>& events,
                         float& best_vx, float& best_vy, float& best_var);
    
    // Cleanup
    void cleanup();
};

} // namespace cmax

#endif // USE_CUDA
