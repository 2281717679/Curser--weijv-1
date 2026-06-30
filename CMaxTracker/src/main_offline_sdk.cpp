/**
 * CMaxTracker Offline - SDK File Reader Version
 * 
 * Process recorded .raw files using Dvsense SDK
 * 
 * Usage: cmax_offline_sdk <raw_file> [options]
 * 
 * Options:
 *   --vx-min           X velocity lower bound (default: -50)
 *   --vx-max           X velocity upper bound (default: 50)
 *   --vy-min           Y velocity lower bound (default: 0)
 *   --vy-max           Y velocity upper bound (default: 500)
 *   --batch-time       Time window per batch in us (default: 10000)
 *   --scale            um/px scale factor (default: 2.0)
 *   -o, --output       Output CSV file path
 *   --no-viz           Disable visualization
 *   --fps              Playback fps for visualization (default: 30)
 */

#include "dvs_event.h"
#include "cmax_engine.h"
#include "visualizer.h"

#include <opencv2/highgui.hpp>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <cstring>

// Dvsense SDK
#include "DvsenseDriver/FileReader/DvsFileReader.h"
#include "DvsenseBase/EventBase/EventTypes.hpp"

// Command line config
struct Config {
    std::string input_file;
    float vx_min = -50.0f;
    float vx_max = 50.0f;
    float vy_min = 0.0f;
    float vy_max = 500.0f;
    uint64_t batch_time_us = 10000;  // 10ms per batch
    float scale_um_per_px = 2.0f;
    std::string output_csv;
    bool visualize = true;
    int playback_fps = 30;
};

void printUsage(const char* program) {
    std::cout << "Usage: " << program << " <raw_file> [options]\n\n"
              << "Options:\n"
              << "  --vx-min           X velocity lower bound (default: -50)\n"
              << "  --vx-max           X velocity upper bound (default: 50)\n"
              << "  --vy-min           Y velocity lower bound (default: 0)\n"
              << "  --vy-max           Y velocity upper bound (default: 500)\n"
              << "  --batch-time       Time window per batch in us (default: 10000)\n"
              << "  --scale            um/px scale factor (default: 2.0)\n"
              << "  -o, --output       Output CSV file path\n"
              << "  --no-viz           Disable visualization\n"
              << "  --fps              Playback fps for visualization (default: 30)\n"
              << "  --help             Show help\n";
}

Config parseArgs(int argc, char** argv) {
    Config config;
    
    if (argc < 2) {
        printUsage(argv[0]);
        exit(1);
    }
    
    config.input_file = argv[1];
    
    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "--vx-min") {
            config.vx_min = std::stof(argv[++i]);
        } else if (arg == "--vx-max") {
            config.vx_max = std::stof(argv[++i]);
        } else if (arg == "--vy-min") {
            config.vy_min = std::stof(argv[++i]);
        } else if (arg == "--vy-max") {
            config.vy_max = std::stof(argv[++i]);
        } else if (arg == "--batch-time") {
            config.batch_time_us = std::stoull(argv[++i]);
        } else if (arg == "--scale") {
            config.scale_um_per_px = std::stof(argv[++i]);
        } else if (arg == "-o" || arg == "--output") {
            config.output_csv = argv[++i];
        } else if (arg == "--no-viz") {
            config.visualize = false;
        } else if (arg == "--fps") {
            config.playback_fps = std::stoi(argv[++i]);
        } else if (arg == "--help") {
            printUsage(argv[0]);
            exit(0);
        }
    }
    
    // Default output filename
    if (config.output_csv.empty()) {
        size_t pos = config.input_file.find_last_of('.');
        if (pos != std::string::npos) {
            config.output_csv = config.input_file.substr(0, pos) + "_cmax_result.csv";
        } else {
            config.output_csv = config.input_file + "_cmax_result.csv";
        }
    }
    
    return config;
}

// Convert SDK Event2D to our Event format
dvs::Event convertEvent(const dvsense::Event2D& e) {
    dvs::Event ev;
    ev.x = e.x;
    ev.y = e.y;
    ev.polarity = e.polarity;
    ev.timestamp = e.timestamp;
    return ev;
}

bool saveCSV(const std::string& filepath, 
             const std::vector<dvs::MotionSample>& samples) {
    std::ofstream file(filepath);
    if (!file.is_open()) {
        std::cerr << "Cannot create output file: " << filepath << std::endl;
        return false;
    }
    
    // Write header
    file << "timestamp_us,time_s,vx_pps,vy_pps,speed_pps,variance,"
         << "displacement_x_um,displacement_y_um,event_count\n";
    
    // Write data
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
    std::cout << "Results saved: " << filepath << "\n";
    return true;
}

int main(int argc, char** argv) {
    Config config = parseArgs(argc, argv);
    
    std::cout << "========================================\n";
    std::cout << "  CMax Tracker - Offline (SDK Reader)\n";
    std::cout << "========================================\n";
    std::cout << "Input file: " << config.input_file << "\n";
    std::cout << "Velocity range: vx[" << config.vx_min << ", " << config.vx_max 
              << "], vy[" << config.vy_min << ", " << config.vy_max << "]\n";
    std::cout << "Batch time: " << config.batch_time_us << " us\n";
    std::cout << "Scale factor: " << config.scale_um_per_px << " um/px\n";
    std::cout << "Output file: " << config.output_csv << "\n";
    std::cout << "Visualization: " << (config.visualize ? "ON" : "OFF") << "\n";
    std::cout << "========================================\n\n";
    
    // Create file reader using SDK
    std::cout << "Loading file: " << config.input_file << "\n";
    dvsense::DvsFile reader = dvsense::DvsFileReader::createFileReader(config.input_file);
    
    if (!reader->loadFile()) {
        std::cerr << "Error: Failed to load file!\n";
        return -1;
    }
    
    // Get file info
    int img_width = reader->getWidth();
    int img_height = reader->getHeight();
    dvsense::TimeStamp start_ts, end_ts;
    reader->getStartTimeStamp(start_ts);
    reader->getEndTimeStamp(end_ts);
    
    std::cout << "File loaded successfully:\n";
    std::cout << "  Resolution: " << img_width << "x" << img_height << "\n";
    std::cout << "  Time range: " << start_ts << " ~ " << end_ts 
              << " (" << (end_ts - start_ts) / 1000.0 << " ms)\n\n";
    
    // Initialize CMax engine
    cmax::CMaxEngine engine(img_width, img_height,
                           config.vx_min, config.vx_max,
                           config.vy_min, config.vy_max);
    
    // Initialize visualizer
    std::unique_ptr<viz::Visualizer> visualizer;
    if (config.visualize) {
        visualizer = std::make_unique<viz::Visualizer>(img_width, img_height);
        visualizer->setScaleFactor(config.scale_um_per_px);
    }
    
    // Processing results
    std::vector<dvs::MotionSample> all_samples;
    
    // State variables
    float displacement_x = 0.0f;
    float displacement_y = 0.0f;
    uint64_t first_timestamp = 0;
    uint64_t last_timestamp = 0;
    bool first_batch = true;
    
    // Statistics
    size_t processed_batches = 0;
    size_t valid_estimates = 0;
    double total_processing_time = 0.0;
    uint64_t total_events = 0;
    
    const int wait_time = static_cast<int>(std::round(1000.0 / config.playback_fps));
    
    std::cout << "Processing... (Press 'q' or ESC to exit, Space to pause)\n\n";
    
    bool paused = false;
    bool stop_application = false;
    
    // Main processing loop
    while (!stop_application && !reader->reachedEndOfEvents()) {
        // Get events for current time window
        auto events_ptr = reader->getNTimeEvents(config.batch_time_us);
        
        if (events_ptr->empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        
        // Convert to our format
        std::vector<dvs::Event> batch;
        batch.reserve(events_ptr->size());
        for (const auto& e : *events_ptr) {
            batch.push_back(convertEvent(e));
        }
        
        total_events += batch.size();
        
        // Timer start
        auto t_start = std::chrono::high_resolution_clock::now();
        
        // Run Contrast Maximization
        dvs::MotionEstimate estimate = engine.estimate(batch);
        
        // Timer end
        auto t_end = std::chrono::high_resolution_clock::now();
        double dt_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
        total_processing_time += dt_ms;
        
        // Calculate displacement
        if (!first_batch) {
            uint64_t dt_us = batch.back().timestamp - last_timestamp;
            float dt_s = static_cast<float>(dt_us) * 1e-6f;
            
            if (estimate.valid) {
                displacement_x += estimate.vx_pps * config.scale_um_per_px * dt_s;
                displacement_y += estimate.vy_pps * config.scale_um_per_px * dt_s;
                valid_estimates++;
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
        
        all_samples.push_back(sample);
        
        // Visualization
        if (config.visualize && visualizer) {
            visualizer->updateRawEvents(batch, 0.85f);
            
            cv::Mat iwe;
            engine.getLastIWEColor(iwe);
            visualizer->updateIWE(iwe, estimate.vx_pps, estimate.vy_pps, estimate.variance);
            
            visualizer->updateMotionData(sample);
            
            int key = visualizer->render();
            if ((key & 0xFF) == 'q' || (key & 0xFF) == 27) {
                stop_application = true;
                std::cout << "\nUser interrupted\n";
                break;
            } else if ((key & 0xFF) == ' ') {
                paused = !paused;
                std::cout << (paused ? "\nPaused" : "\nResumed") << "\n";
            }
            
            if (!paused) {
                // Playback speed control
                std::this_thread::sleep_for(std::chrono::milliseconds(wait_time));
            }
        }
        
        // Console progress output
        processed_batches++;
        if (processed_batches % 10 == 0 || !estimate.valid) {
            std::cout << "\rBatch: " << processed_batches 
                      << " | Time: " << std::fixed << std::setprecision(2) << sample.time_s << "s"
                      << " | Events: " << batch.size()
                      << " | Velocity: (" << std::setprecision(1) << estimate.vx_pps 
                      << ", " << estimate.vy_pps << ") px/s"
                      << " | Variance: " << std::setprecision(2) << estimate.variance
                      << " | Valid: " << (estimate.valid ? "YES" : "NO")
                      << " | Proc: " << std::setprecision(1) << dt_ms << "ms"
                      << std::flush;
        }
    }
    
    std::cout << "\n\n========================================\n";
    std::cout << "Processing Complete\n";
    std::cout << "========================================\n";
    std::cout << "Total batches: " << processed_batches << "\n";
    std::cout << "Total events: " << total_events << "\n";
    std::cout << "Valid estimates: " << valid_estimates << " (" 
              << (100.0f * valid_estimates / processed_batches) << "%)\n";
    std::cout << "Avg processing time: " << (total_processing_time / processed_batches) << " ms\n";
    std::cout << "Est. real-time capability: " << (1000.0 / (total_processing_time / processed_batches)) << " Hz\n";
    std::cout << "Final displacement: X=" << displacement_x << " um, Y=" << displacement_y << " um\n";
    std::cout << "========================================\n";
    
    // Save results
    if (!all_samples.empty()) {
        saveCSV(config.output_csv, all_samples);
    }
    
    std::cout << "\nDone!\n";
    return 0;
}
