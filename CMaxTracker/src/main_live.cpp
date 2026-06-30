/**
 * CMaxTracker Live - Real-time camera version
 * 
 * Real-time Contrast Maximization with Dvsense camera
 * 
 * Usage: cmax_live [options]
 * 
 * Options:
 *   --vx-min           X velocity lower bound (default: -50)
 *   --vx-max           X velocity upper bound (default: 50)
 *   --vy-min           Y velocity lower bound (default: 0)
 *   --vy-max           Y velocity upper bound (default: 500)
 *   --batch-size       Events per batch (default: 5000)
 *   --scale            um/px scale factor (default: 2.0)
 *   -o, --output       Output CSV file
 */

#include "dvs_event.h"
#include "cmax_engine.h"
#include "visualizer.h"

#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <mutex>
#include <thread>
#include <atomic>
#include <queue>

// Dvsense SDK
#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseBase/EventBase/EventTypes.hpp"

// Command line config
struct Config {
    float vx_min = -50.0f;
    float vx_max = 50.0f;
    float vy_min = 0.0f;
    float vy_max = 500.0f;
    size_t batch_size = 5000;
    float scale_um_per_px = 2.0f;
    std::string output_csv;
    bool save_to_file = false;
};

void printUsage(const char* program) {
    std::cout << "Usage: " << program << " [options]\n\n"
              << "Options:\n"
              << "  --vx-min           X velocity lower bound (default: -50)\n"
              << "  --vx-max           X velocity upper bound (default: 50)\n"
              << "  --vy-min           Y velocity lower bound (default: 0)\n"
              << "  --vy-max           Y velocity upper bound (default: 500)\n"
              << "  --batch-size       Events per batch (default: 5000)\n"
              << "  --scale            um/px scale factor (default: 2.0)\n"
              << "  -o, --output       Output CSV file\n"
              << "  --save             Enable recording to raw file\n"
              << "  --help             Show help\n";
}

Config parseArgs(int argc, char** argv) {
    Config config;
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "--vx-min") {
            config.vx_min = std::stof(argv[++i]);
        } else if (arg == "--vx-max") {
            config.vx_max = std::stof(argv[++i]);
        } else if (arg == "--vy-min") {
            config.vy_min = std::stof(argv[++i]);
        } else if (arg == "--vy-max") {
            config.vy_max = std::stof(argv[++i]);
        } else if (arg == "--batch-size") {
            config.batch_size = std::stoul(argv[++i]);
        } else if (arg == "--scale") {
            config.scale_um_per_px = std::stof(argv[++i]);
        } else if (arg == "-o" || arg == "--output") {
            config.output_csv = argv[++i];
        } else if (arg == "--save") {
            config.save_to_file = true;
        } else if (arg == "--help") {
            printUsage(argv[0]);
            exit(0);
        }
    }
    
    // Default output filename
    if (config.output_csv.empty()) {
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        #ifdef _WIN32
        struct tm timeinfo;
        localtime_s(&timeinfo, &time_t);
        ss << "cmax_live_" << std::put_time(&timeinfo, "%Y%m%d_%H%M%S") << ".csv";
        #else
        struct tm timeinfo;
        localtime_r(&time_t, &timeinfo);
        ss << "cmax_live_" << std::put_time(&timeinfo, "%Y%m%d_%H%M%S") << ".csv";
        #endif
        config.output_csv = ss.str();
    }
    
    return config;
}

// Global data for thread communication
struct SharedData {
    std::mutex mutex;
    std::queue<std::vector<dvs::Event>> event_batches;
    std::atomic<bool> new_batch_available{false};
    std::atomic<bool> stop_flag{false};
    
    // For visualization
    std::vector<dvs::Event> latest_events;
    cv::Mat latest_iwe;
    dvs::MotionSample latest_sample;
    std::atomic<bool> new_result_available{false};
};

SharedData g_shared;

// Convert SDK Event2D to our Event format
dvs::Event convertEvent(const dvsense::Event2D& e) {
    dvs::Event ev;
    ev.x = e.x;
    ev.y = e.y;
    ev.polarity = e.polarity;
    ev.timestamp = e.timestamp;
    return ev;
}

// Event callback from camera
void eventCallback(const dvsense::Event2D* begin, const dvsense::Event2D* end) {
    static std::vector<dvs::Event> buffer;
    static std::mutex buffer_mutex;
    
    // Convert and buffer events
    {
        std::lock_guard<std::mutex> lock(buffer_mutex);
        for (auto it = begin; it != end; ++it) {
            if (it->x < 1280 && it->y < 720) {  // Bounds check
                buffer.push_back(convertEvent(*it));
            }
        }
        
        // When buffer is full enough, send to processing queue
        if (buffer.size() >= 5000) {
            std::lock_guard<std::mutex> queue_lock(g_shared.mutex);
            g_shared.event_batches.push(buffer);
            g_shared.new_batch_available = true;
            buffer.clear();
        }
    }
}

// Processing thread function
void processingThread(const Config& config, int img_width, int img_height) {
    // Initialize CMax engine
    cmax::CMaxEngine engine(img_width, img_height,
                           config.vx_min, config.vx_max,
                           config.vy_min, config.vy_max);
    
    std::vector<dvs::MotionSample> samples;
    float displacement_x = 0.0f;
    float displacement_y = 0.0f;
    uint64_t first_timestamp = 0;
    uint64_t last_timestamp = 0;
    bool first_batch = true;
    size_t processed_count = 0;
    
    std::cout << "Processing thread started...\n";
    
    while (!g_shared.stop_flag) {
        std::vector<dvs::Event> batch;
        
        // Wait for new batch
        {
            std::unique_lock<std::mutex> lock(g_shared.mutex);
            if (g_shared.event_batches.empty()) {
                lock.unlock();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            batch = std::move(g_shared.event_batches.front());
            g_shared.event_batches.pop();
        }
        
        if (batch.empty()) continue;
        
        // Process batch with CMax
        auto t_start = std::chrono::high_resolution_clock::now();
        dvs::MotionEstimate estimate = engine.estimate(batch);
        auto t_end = std::chrono::high_resolution_clock::now();
        double dt_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
        
        // Calculate displacement
        if (!first_batch) {
            uint64_t dt_us = batch.back().timestamp - last_timestamp;
            float dt_s = static_cast<float>(dt_us) * 1e-6f;
            
            if (estimate.valid) {
                displacement_x += estimate.vx_pps * config.scale_um_per_px * dt_s;
                displacement_y += estimate.vy_pps * config.scale_um_per_px * dt_s;
            }
        } else {
            first_timestamp = batch.front().timestamp;
            first_batch = false;
        }
        last_timestamp = batch.back().timestamp;
        
        // Create sample
        dvs::MotionSample sample;
        sample.timestamp_us = estimate.timestamp;
        sample.time_s = static_cast<float>(estimate.timestamp - first_timestamp) * 1e-6f;
        sample.vx_pps = estimate.vx_pps;
        sample.vy_pps = estimate.vy_pps;
        sample.speed_pps = std::sqrt(estimate.vx_pps * estimate.vx_pps + 
                                     estimate.vy_pps * estimate.vy_pps);
        sample.variance = estimate.variance;
        sample.displacement_x = displacement_x;
        sample.displacement_y = displacement_y;
        sample.event_count = static_cast<int>(batch.size());
        
        samples.push_back(sample);
        processed_count++;
        
        // Update shared data for visualization
        {
            std::lock_guard<std::mutex> lock(g_shared.mutex);
            g_shared.latest_events = batch;
            engine.getLastIWEColor(g_shared.latest_iwe);
            g_shared.latest_sample = sample;
            g_shared.new_result_available = true;
        }
        
        // Console output every 10 batches
        if (processed_count % 10 == 0) {
            std::cout << "\rBatch: " << processed_count 
                      << " | Time: " << std::fixed << std::setprecision(2) << sample.time_s << "s"
                      << " | Velocity: (" << std::setprecision(1) << estimate.vx_pps 
                      << ", " << estimate.vy_pps << ") px/s"
                      << " | Valid: " << (estimate.valid ? "YES" : "NO")
                      << " | Proc: " << std::setprecision(1) << dt_ms << "ms"
                      << std::flush;
        }
    }
    
    // Save results
    if (!samples.empty()) {
        std::ofstream file(config.output_csv);
        if (file.is_open()) {
            file << "timestamp_us,time_s,vx_pps,vy_pps,speed_pps,variance,"
                 << "displacement_x_um,displacement_y_um,event_count\n";
            file << std::fixed << std::setprecision(4);
            for (const auto& s : samples) {
                file << s.timestamp_us << ","
                     << s.time_s << ","
                     << s.vx_pps << ","
                     << s.vy_pps << ","
                     << s.speed_pps << ","
                     << s.variance << ","
                     << s.displacement_x << ","
                     << s.displacement_y << ","
                     << s.event_count << "\n";
            }
            file.close();
            std::cout << "\nResults saved: " << config.output_csv << "\n";
        }
    }
    
    std::cout << "Processing thread stopped.\n";
}

int main(int argc, char** argv) {
    Config config = parseArgs(argc, argv);
    
    std::cout << "========================================\n";
    std::cout << "  CMax Tracker - Live Camera\n";
    std::cout << "========================================\n";
    std::cout << "Velocity range: vx[" << config.vx_min << ", " << config.vx_max 
              << "], vy[" << config.vy_min << ", " << config.vy_max << "]\n";
    std::cout << "Batch size: " << config.batch_size << " events\n";
    std::cout << "Scale factor: " << config.scale_um_per_px << " um/px\n";
    std::cout << "Output file: " << config.output_csv << "\n";
    std::cout << "========================================\n\n";
    
    // Initialize camera manager
    dvsense::DvsCameraManager cameraManager;
    dvsense::CameraDevice camera;
    
    int img_width = 1280;
    int img_height = 720;
    bool camera_ready = false;
    
    // Wait for camera connection
    std::cout << "Waiting for camera connection...\n";
    while (!camera_ready) {
        const auto camera_descs = cameraManager.getCameraDescs();
        
        if (!camera_descs.empty()) {
            std::cout << "Found " << camera_descs.size() << " camera(s):\n";
            for (const auto& desc : camera_descs) {
                std::cout << "  - " << desc.manufacturer << " : " << desc.serial << "\n";
            }
            
            // Open first camera
            camera = cameraManager.openCamera(camera_descs[0].serial);
            if (camera) {
                img_width = camera->getWidth();
                img_height = camera->getHeight();
                camera_ready = true;
                std::cout << "Camera opened: " << img_width << "x" << img_height << "\n";
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        }
    }
    
    // Initialize visualizer
    viz::Visualizer visualizer(img_width, img_height);
    visualizer.setScaleFactor(config.scale_um_per_px);
    
    // Setup event callback
    camera->setBatchEventsNum(config.batch_size);
    camera->addEventsStreamHandleCallback(eventCallback);
    
    // Start camera
    camera->start();
    std::cout << "Camera started. Processing...\n";
    std::cout << "Press 'q' or ESC to exit\n\n";
    
    // Start processing thread
    std::thread processor(processingThread, config, img_width, img_height);
    
    // Main visualization loop
    const int fps = 25;
    const int wait_time = static_cast<int>(std::round(1000.0 / fps));
    
    bool running = true;
    while (running) {
        // Update visualization if new data available
        if (g_shared.new_result_available) {
            std::vector<dvs::Event> events;
            cv::Mat iwe;
            dvs::MotionSample sample;
            
            {
                std::lock_guard<std::mutex> lock(g_shared.mutex);
                events = g_shared.latest_events;
                g_shared.latest_iwe.copyTo(iwe);
                sample = g_shared.latest_sample;
                g_shared.new_result_available = false;
            }
            
            if (!events.empty()) {
                visualizer.updateRawEvents(events, 0.85f);  // Faster decay for clearer motion
            }
            if (!iwe.empty()) {
                visualizer.updateIWE(iwe, sample.vx_pps, sample.vy_pps, sample.variance);
            }
            visualizer.updateMotionData(sample);
        }
        
        // Render
        int key = visualizer.render();
        if ((key & 0xFF) == 'q' || (key & 0xFF) == 27) {
            running = false;
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(wait_time));
    }
    
    // Cleanup
    std::cout << "\nStopping...\n";
    g_shared.stop_flag = true;
    
    if (camera && camera->isConnected()) {
        camera->stop();
    }
    
    processor.join();
    
    std::cout << "Done!\n";
    return 0;
}
