/**
 * CMaxTracker - Offline Test Program
 * 
 * Test Contrast Maximization algorithm with recorded .raw files
 * 
 * Usage: cmax_offline <raw_file> [options]
 * 
 * Options:
 *   -w, --width        Image width (default: 1280)
 *   -h, --height       Image height (default: 720)
 *   --vx-min           X velocity search lower bound (default: -50)
 *   --vx-max           X velocity search upper bound (default: 50)
 *   --vy-min           Y velocity search lower bound (default: 0)
 *   --vy-max           Y velocity search upper bound (default: 500)
 *   --batch-size       Batch event count (default: 5000)
 *   --batch-time       Batch time window us (default: 10000)
 *   --scale            um/pixel scale factor (default: 2.0)
 *   -o, --output       Output CSV file path
 *   --no-viz           Disable visualization window
 */

#include "dvs_event.h"
#include "cmax_engine.h"
#include "raw_file_reader.h"
#include "visualizer.h"

#include <opencv2/highgui.hpp>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <cstring>

// Command line argument parsing
struct Config {
    std::string input_file;
    int img_width = 1280;
    int img_height = 720;
    float vx_min = -50.0f;
    float vx_max = 50.0f;
    float vy_min = 0.0f;
    float vy_max = 500.0f;
    size_t batch_size = 5000;
    uint64_t batch_time_us = 10000;
    float scale_um_per_px = 2.0f;
    std::string output_csv;
    bool visualize = true;
};

void printUsage(const char* program) {
    std::cout << "Usage: " << program << " <raw_file> [options]\n\n"
              << "Options:\n"
              << "  -w, --width        Image width (default: 1280)\n"
              << "  -h, --height       Image height (default: 720)\n"
              << "  --vx-min           X velocity lower bound px/s (default: -50)\n"
              << "  --vx-max           X velocity upper bound px/s (default: 50)\n"
              << "  --vy-min           Y velocity lower bound px/s (default: 0)\n"
              << "  --vy-max           Y velocity upper bound px/s (default: 500)\n"
              << "  --batch-size       Batch event count (default: 5000)\n"
              << "  --batch-time       Batch time window us (default: 10000)\n"
              << "  --scale            um/px scale factor (default: 2.0)\n"
              << "  -o, --output       Output CSV file path\n"
              << "  --no-viz           Disable visualization\n"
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
        
        if (arg == "-w" || arg == "--width") {
            config.img_width = std::stoi(argv[++i]);
        } else if (arg == "-h" || arg == "--height") {
            config.img_height = std::stoi(argv[++i]);
        } else if (arg == "--vx-min") {
            config.vx_min = std::stof(argv[++i]);
        } else if (arg == "--vx-max") {
            config.vx_max = std::stof(argv[++i]);
        } else if (arg == "--vy-min") {
            config.vy_min = std::stof(argv[++i]);
        } else if (arg == "--vy-max") {
            config.vy_max = std::stof(argv[++i]);
        } else if (arg == "--batch-size") {
            config.batch_size = std::stoul(argv[++i]);
        } else if (arg == "--batch-time") {
            config.batch_time_us = std::stoull(argv[++i]);
        } else if (arg == "--scale") {
            config.scale_um_per_px = std::stof(argv[++i]);
        } else if (arg == "-o" || arg == "--output") {
            config.output_csv = argv[++i];
        } else if (arg == "--no-viz") {
            config.visualize = false;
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

void printConfig(const Config& config) {
    std::cout << "========================================\n";
    std::cout << "  CMax Tracker - Offline Test\n";
    std::cout << "========================================\n";
    std::cout << "Input file: " << config.input_file << "\n";
    std::cout << "Image size: " << config.img_width << "x" << config.img_height << "\n";
    std::cout << "Velocity search range:\n";
    std::cout << "  vx: [" << config.vx_min << ", " << config.vx_max << "] px/s\n";
    std::cout << "  vy: [" << config.vy_min << ", " << config.vy_max << "] px/s\n";
    std::cout << "Batch size: " << config.batch_size << " events\n";
    std::cout << "Batch time: " << config.batch_time_us << " us\n";
    std::cout << "Scale factor: " << config.scale_um_per_px << " um/px\n";
    std::cout << "Output file: " << config.output_csv << "\n";
    std::cout << "Visualization: " << (config.visualize ? "ON" : "OFF") << "\n";
    std::cout << "========================================\n\n";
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
    // Parse arguments
    Config config = parseArgs(argc, argv);
    printConfig(config);
    
    // Open recorded file
    dvs::RawFileReader reader;
    if (!reader.open(config.input_file)) {
        std::cerr << "Error: Cannot open input file\n";
        return -1;
    }
    
    std::cout << reader.getInfo() << "\n";
    
    // Read all events
    std::cout << "Reading events...\n";
    auto all_events = reader.readAll();
    if (all_events.empty()) {
        std::cerr << "Error: No events read\n";
        return -1;
    }
    std::cout << "Total events read: " << all_events.size() << "\n\n";
    
    // Initialize CMax engine
    cmax::CMaxEngine engine(
        config.img_width, config.img_height,
        config.vx_min, config.vx_max,
        config.vy_min, config.vy_max
    );
    
    // Initialize visualizer
    std::unique_ptr<viz::Visualizer> visualizer;
    if (config.visualize) {
        visualizer = std::make_unique<viz::Visualizer>(
            config.img_width, config.img_height
        );
        visualizer->setScaleFactor(config.scale_um_per_px);
    }
    
    // Batch processor
    dvs::BatchProcessor batcher(all_events, config.batch_size, config.batch_time_us);
    
    // Processing results
    std::vector<dvs::MotionSample> all_samples;
    all_samples.reserve(batcher.getTotalBatches());
    
    // State variables
    float displacement_x = 0.0f;
    float displacement_y = 0.0f;
    uint64_t first_timestamp = all_events.front().timestamp;
    uint64_t last_timestamp = all_events.front().timestamp;
    
    // Statistics
    size_t processed_batches = 0;
    size_t valid_estimates = 0;
    double total_processing_time = 0.0;
    
    std::cout << "Processing... (Press ESC to exit)\n\n";
    
    // Main processing loop
    while (batcher.hasMore()) {
        // Get next batch
        auto batch = batcher.getNextBatch();
        if (batch.empty()) break;
        
        // Start timer
        auto t_start = std::chrono::high_resolution_clock::now();
        
        // Run Contrast Maximization
        dvs::MotionEstimate estimate = engine.estimate(batch);
        
        // End timer
        auto t_end = std::chrono::high_resolution_clock::now();
        double dt_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
        total_processing_time += dt_ms;
        
        // Calculate displacement (integration)
        if (processed_batches > 0) {
            uint64_t dt_us = batch.back().timestamp - last_timestamp;
            float dt_s = static_cast<float>(dt_us) * 1e-6f;
            
            if (estimate.valid) {
                displacement_x += estimate.vx_pps * config.scale_um_per_px * dt_s;
                displacement_y += estimate.vy_pps * config.scale_um_per_px * dt_s;
                valid_estimates++;
            }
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
        
        // Update visualization
        if (config.visualize && visualizer) {
            // Update raw events
            visualizer->updateRawEvents(batch, 0.95f);
            
            // Update IWE
            cv::Mat iwe;
            engine.getLastIWEColor(iwe);
            visualizer->updateIWE(iwe, estimate.vx_pps, estimate.vy_pps, estimate.variance);
            
            // Update motion data
            visualizer->updateMotionData(sample);
            
            // Render
            int key = visualizer->render();
            if (key == 27) {  // ESC exit
                std::cout << "\nUser interrupted\n";
                break;
            }
        }
        
        // Console progress output
        processed_batches++;
        if (processed_batches % 10 == 0 || !estimate.valid) {
            std::cout << "\rBatch: " << processed_batches 
                      << "/" << batcher.getTotalBatches()
                      << " | Time: " << std::fixed << std::setprecision(2) << sample.time_s << "s"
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
    
    // Save snapshot (if visualization enabled)
    if (config.visualize && visualizer) {
        std::string snapshot = config.output_csv.substr(0, config.output_csv.find_last_of('.')) + "_snapshot.png";
        // visualizer->saveFrames(snapshot);
        std::cout << "Visualization snapshot: " << snapshot << "\n";
    }
    
    std::cout << "\nDone!\n";
    return 0;
}
