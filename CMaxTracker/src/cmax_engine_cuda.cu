#include <cuda_runtime.h>
#include <device_launch_parameters.h>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "dvs_event.h"
#include "cmax_engine_cuda.cuh"

namespace cmax {

// Note: CudaEvent is defined in the header file cmax_engine_cuda.cuh

// CUDA Kernels
__global__ void generateIWEKernel(CudaEvent* events, int num_events,
                                  float vx, float vy, uint64_t t_ref,
                                  float* iwe, int width, int height)
{
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx >= num_events) return;
    
    CudaEvent e = events[idx];
    
    // Time difference in seconds
    float dt = (float)(e.timestamp - t_ref) * 1e-6f;
    
    // Motion compensation: project event backward
    float x_proj = (float)e.x - vx * dt;
    float y_proj = (float)e.y - vy * dt;
    
    // Bilinear interpolation weights
    int x0 = (int)floorf(x_proj);
    int y0 = (int)floorf(y_proj);
    float fx = x_proj - (float)x0;
    float fy = y_proj - (float)y0;
    
    // Boundary check
    if (x0 < 0 || x0 >= width - 1 || y0 < 0 || y0 >= height - 1) return;
    
    // Bilinear weights
    float w00 = (1.0f - fx) * (1.0f - fy);
    float w01 = (1.0f - fx) * fy;
    float w10 = fx * (1.0f - fy);
    float w11 = fx * fy;
    
    // Atomic accumulation to prevent race conditions
    atomicAdd(&iwe[y0 * width + x0], w00);
    atomicAdd(&iwe[(y0 + 1) * width + x0], w01);
    atomicAdd(&iwe[y0 * width + (x0 + 1)], w10);
    atomicAdd(&iwe[(y0 + 1) * width + (x0 + 1)], w11);
}

__global__ void computeVarianceKernel(float* iwe, int size, float* result, int* result_count)
{
    extern __shared__ float shared_data[];
    
    int tid = threadIdx.x;
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    
    // Load data into shared memory
    float val = (idx < size) ? iwe[idx] : 0.0f;
    shared_data[tid] = val;
    shared_data[tid + blockDim.x] = val * val;  // For sum of squares
    __syncthreads();
    
    // Parallel reduction for sum
    for (int s = blockDim.x / 2; s > 0; s >>= 1) {
        if (tid < s) {
            shared_data[tid] += shared_data[tid + s];
            shared_data[tid + blockDim.x] += shared_data[tid + s + blockDim.x];
        }
        __syncthreads();
    }
    
    // Write results
    if (tid == 0) {
        int res_idx = atomicAdd(result_count, 1);
        result[res_idx * 2] = shared_data[0];          // Sum
        result[res_idx * 2 + 1] = shared_data[blockDim.x];  // Sum of squares
    }
}

// Constructor
CMaxEngineCUDA::CMaxEngineCUDA(int img_width, int img_height,
                                 float vx_min, float vx_max,
                                 float vy_min, float vy_max,
                                 int coarse_steps, int fine_steps)
    : W_(img_width), H_(img_height),
      vx_min_(vx_min), vx_max_(vx_max),
      vy_min_(vy_min), vy_max_(vy_max),
      coarse_steps_(coarse_steps), fine_steps_(fine_steps),
      variance_threshold_(0.1f),
      device_id_(0), d_iwe_buffer_(nullptr),
      d_events_buffer_(nullptr), d_variance_buffer_(nullptr),
      max_events_capacity_(100000), last_vx_(0), last_vy_(0),
      has_last_estimate_(false), last_kernel_time_ms_(0),
      total_gpu_time_ms_(0),       initialized_(false)
{
    std::cout << "[CUDA] Constructor called: W=" << W_ << ", H=" << H_ << std::endl;
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
    
    if (initialize()) {
        std::cout << "[CUDA] Engine initialized successfully on " 
                  << device_prop_.name << std::endl;
    } else {
        std::cerr << "[CUDA] Failed to initialize GPU engine" << std::endl;
    }
}

// Destructor
CMaxEngineCUDA::~CMaxEngineCUDA()
{
    cleanup();
}

// Initialize CUDA
bool CMaxEngineCUDA::initialize()
{
    std::cout << "[CUDA] Initializing..." << std::endl;
    
    // Check device
    int device_count = 0;
    cudaError_t err = cudaGetDeviceCount(&device_count);
    if (err != cudaSuccess) {
        std::cerr << "[CUDA] cudaGetDeviceCount failed: " 
                  << cudaGetErrorString(err) << " (code: " << err << ")" << std::endl;
        return false;
    }
    
    std::cout << "[CUDA] Found " << device_count << " device(s)" << std::endl;
    
    if (device_count == 0) {
        std::cerr << "[CUDA] No CUDA devices found" << std::endl;
        return false;
    }
    
    // Select device (RTX 3050 should be device 0)
    cudaSetDevice(device_id_);
    cudaGetDeviceProperties(&device_prop_, device_id_);
    
    // Check compute capability (RTX 3050 is 8.6)
    if (device_prop_.major < 5) {
        std::cerr << "[CUDA] Device compute capability too low: " 
                  << device_prop_.major << "." << device_prop_.minor << std::endl;
        return false;
    }
    
    // Allocate device memory
    std::cout << "[CUDA] Allocating device memory..." << std::endl;
    size_t iwe_size = W_ * H_ * sizeof(float);
    std::cout << "[CUDA] IWE buffer size: " << iwe_size << " bytes (" << W_ << "x" << H_ << ")" << std::endl;
    
    err = cudaMalloc(&d_iwe_buffer_, iwe_size);
    if (err != cudaSuccess) {
        std::cerr << "[CUDA] Failed to allocate IWE buffer: " 
                  << cudaGetErrorString(err) << " (code: " << err << ")" << std::endl;
        return false;
    }
    std::cout << "[CUDA] IWE buffer allocated successfully" << std::endl;
    
    err = cudaMalloc(&d_events_buffer_, max_events_capacity_ * sizeof(CudaEvent));
    if (err != cudaSuccess) {
        std::cerr << "[CUDA] Failed to allocate events buffer: "
                  << cudaGetErrorString(err) << " (code: " << err << ")" << std::endl;
        cudaFree(d_iwe_buffer_);
        d_iwe_buffer_ = nullptr;
        return false;
    }
    std::cout << "[CUDA] Events buffer allocated successfully" << std::endl;
    
    // For variance computation (max 1024 blocks)
    err = cudaMalloc(&d_variance_buffer_, 2048 * sizeof(float));
    if (err != cudaSuccess) {
        std::cerr << "[CUDA] Failed to allocate variance buffer" << std::endl;
        return false;
    }
    
    // Create events for timing
    cudaEventCreate(&start_event_);
    cudaEventCreate(&stop_event_);
    
    initialized_ = true;
    return true;
}

// Print GPU information
void CMaxEngineCUDA::printGPUInfo()
{
    if (!initialized_) {
        std::cout << "[CUDA] Not initialized" << std::endl;
        return;
    }
    
    std::cout << "[CUDA] Device: " << device_prop_.name << std::endl;
    std::cout << "[CUDA] Compute Capability: " << device_prop_.major << "." 
              << device_prop_.minor << std::endl;
    std::cout << "[CUDA] Total Memory: " << (device_prop_.totalGlobalMem / 1024 / 1024) 
              << " MB" << std::endl;
    std::cout << "[CUDA] Multiprocessors: " << device_prop_.multiProcessorCount << std::endl;
    std::cout << "[CUDA] Max Threads/Block: " << device_prop_.maxThreadsPerBlock << std::endl;
}

// Launch IWE generation kernel
void CMaxEngineCUDA::launchGenerateIWEKernel(const std::vector<dvs::Event>& events,
                                              float vx, float vy, float* d_iwe)
{
    int num_events = static_cast<int>(events.size());
    if (num_events == 0) return;
    
    // Copy events to device if needed
    if (num_events > max_events_capacity_) {
        // Reallocate with more capacity
        cudaFree(d_events_buffer_);
        max_events_capacity_ = num_events * 2;
        cudaMalloc(&d_events_buffer_, max_events_capacity_ * sizeof(CudaEvent));
    }
    
    // Convert and copy events
    std::vector<CudaEvent> cuda_events(num_events);
    for (int i = 0; i < num_events; ++i) {
        cuda_events[i].x = events[i].x;
        cuda_events[i].y = events[i].y;
        cuda_events[i].polarity = events[i].polarity;
        cuda_events[i].timestamp = events[i].timestamp;
    }
    
    cudaMemcpy(d_events_buffer_, cuda_events.data(), 
               num_events * sizeof(CudaEvent), cudaMemcpyHostToDevice);
    
    // Clear IWE buffer
    cudaMemset(d_iwe, 0, W_ * H_ * sizeof(float));
    
    // Launch kernel
    int threads = 256;
    int blocks = (num_events + threads - 1) / threads;
    
    cudaEventRecord(start_event_);
    
    generateIWEKernel<<<blocks, threads>>>(
        d_events_buffer_, num_events, vx, vy, 
        events[0].timestamp, d_iwe, W_, H_
    );
    
    cudaEventRecord(stop_event_);
    cudaEventSynchronize(stop_event_);
    
    float ms;
    cudaEventElapsedTime(&ms, start_event_, stop_event_);
    last_kernel_time_ms_ = ms;
    total_gpu_time_ms_ += ms;
}

// Compute variance on GPU
float CMaxEngineCUDA::computeVarianceGPU(float* d_iwe)
{
    // Simplified: copy back and compute on CPU for now
    // Full GPU reduction can be added later
    std::vector<float> h_iwe(W_ * H_);
    cudaMemcpy(h_iwe.data(), d_iwe, W_ * H_ * sizeof(float), cudaMemcpyDeviceToHost);
    
    double sum = 0.0, sum_sq = 0.0;
    for (float val : h_iwe) {
        sum += val;
        sum_sq += val * val;
    }
    
    int n = W_ * H_;
    double mean = sum / n;
    double variance = (sum_sq / n) - (mean * mean);
    
    return static_cast<float>(variance);
}

// Coarse grid search on GPU
void CMaxEngineCUDA::coarseSearchGPU(const std::vector<dvs::Event>& events,
                                        float& best_vx, float& best_vy, float& best_var)
{
    best_var = 0.0f;
    best_vx = vx_min_;
    best_vy = vy_min_;
    
    // Grid search parameters
    float vx_step = (vx_max_ - vx_min_) / coarse_steps_;
    float vy_step = (vy_max_ - vy_min_) / coarse_steps_;
    
    // Try all grid points
    for (int i = 0; i <= coarse_steps_; ++i) {
        for (int j = 0; j <= coarse_steps_; ++j) {
            float vx = vx_min_ + i * vx_step;
            float vy = vy_min_ + j * vy_step;
            
            // Generate IWE on GPU
            launchGenerateIWEKernel(events, vx, vy, d_iwe_buffer_);
            
            // Compute variance
            float var = computeVarianceGPU(d_iwe_buffer_);
            
            if (var > best_var) {
                best_var = var;
                best_vx = vx;
                best_vy = vy;
                
                // Copy IWE back to host for visualization
                if (var > variance_threshold_) {
                    cudaMemcpy(last_iwe_.data, d_iwe_buffer_, 
                               W_ * H_ * sizeof(float), cudaMemcpyDeviceToHost);
                }
            }
        }
    }
}

// Main estimation function
dvs::MotionEstimate CMaxEngineCUDA::estimate(const std::vector<dvs::Event>& events)
{
    dvs::MotionEstimate result;
    
    if (events.empty() || !initialized_) {
        result.valid = false;
        return result;
    }
    
    // Coarse search on GPU
    float coarse_vx = 0, coarse_vy = 0, coarse_var = 0;
    coarseSearchGPU(events, coarse_vx, coarse_vy, coarse_var);
    
    // Fine search (on CPU for simplicity, or can also be GPU)
    float vx_step = (vx_max_ - vx_min_) / coarse_steps_;
    float vy_step = (vy_max_ - vy_min_) / coarse_steps_;
    float fine_range = std::max(vx_step, vy_step);
    float fine_step = fine_range / fine_steps_;
    
    float best_vx = coarse_vx, best_vy = coarse_vy, best_var = coarse_var;
    
    for (int i = -fine_steps_; i <= fine_steps_; ++i) {
        for (int j = -fine_steps_; j <= fine_steps_; ++j) {
            float vx = coarse_vx + i * fine_step;
            float vy = coarse_vy + j * fine_step;
            
            if (vx < vx_min_ || vx > vx_max_ || vy < vy_min_ || vy > vy_max_)
                continue;
            
            launchGenerateIWEKernel(events, vx, vy, d_iwe_buffer_);
            float var = computeVarianceGPU(d_iwe_buffer_);
            
            if (var > best_var) {
                best_var = var;
                best_vx = vx;
                best_vy = vy;
                cudaMemcpy(last_iwe_.data, d_iwe_buffer_, 
                           W_ * H_ * sizeof(float), cudaMemcpyDeviceToHost);
            }
        }
    }
    
    // Fill result
    result.vx_pps = best_vx;
    result.vy_pps = best_vy;
    result.variance = best_var;
    result.timestamp = events.back().timestamp;
    result.valid = (best_var > variance_threshold_);
    
    if (result.valid) {
        last_vx_ = best_vx;
        last_vy_ = best_vy;
        has_last_estimate_ = true;
    }
    
    return result;
}

// Get last IWE
void CMaxEngineCUDA::getLastIWE(cv::Mat& out) const
{
    last_iwe_.copyTo(out);
}

// Get last IWE as color image
void CMaxEngineCUDA::getLastIWEColor(cv::Mat& out, int colormap) const
{
    if (last_iwe_.empty()) {
        out = cv::Mat::zeros(H_, W_, CV_8UC3);
        return;
    }
    
    cv::Mat normalized;
    cv::normalize(last_iwe_, normalized, 0, 255, cv::NORM_MINMAX, CV_8U);
    cv::applyColorMap(normalized, out, colormap);
}

// Set search range
void CMaxEngineCUDA::setSearchRange(float vx_min, float vx_max,
                                     float vy_min, float vy_max)
{
    vx_min_ = vx_min;
    vx_max_ = vx_max;
    vy_min_ = vy_min;
    vy_max_ = vy_max;
}

// Set grid steps
void CMaxEngineCUDA::setGridSteps(int coarse_steps, int fine_steps)
{
    coarse_steps_ = coarse_steps;
    fine_steps_ = fine_steps;
}

// Set variance threshold
void CMaxEngineCUDA::setVarianceThreshold(float threshold)
{
    variance_threshold_ = threshold;
}

// Reset
void CMaxEngineCUDA::reset()
{
    last_iwe_ = cv::Mat::zeros(H_, W_, CV_32F);
    last_vx_ = 0;
    last_vy_ = 0;
    has_last_estimate_ = false;
    total_gpu_time_ms_ = 0;
}

// Cleanup
void CMaxEngineCUDA::cleanup()
{
    if (d_iwe_buffer_) cudaFree(d_iwe_buffer_);
    if (d_events_buffer_) cudaFree(d_events_buffer_);
    if (d_variance_buffer_) cudaFree(d_variance_buffer_);
    
    cudaEventDestroy(start_event_);
    cudaEventDestroy(stop_event_);
    
    d_iwe_buffer_ = nullptr;
    d_events_buffer_ = nullptr;
    d_variance_buffer_ = nullptr;
}

} // namespace cmax
