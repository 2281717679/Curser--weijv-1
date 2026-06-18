#include <iostream>
#include <iomanip>
#include "DvsenseDriver/FileReader/RawFileReader.h"
#include "DvsenseBase/logging/logger.hh"

/**
 * \~english @brief Sample program to demonstrate trigger detection in RAW event files
 * \~chinese @brief 用于演示RAW事件文件中触发器检测的示例程序
 * 
 * \~english This program loads a RAW event file and extracts all trigger events,
 * displaying their ID, polarity, and timestamp information.
 * \~chinese 本程序加载RAW事件文件并提取所有触发器事件，
 * 显示它们的ID、极性和时间戳信息。
 */

void printUsage(const char* program_name) {
    std::cout << "Usage: " << program_name << " <event_file_path> [options]" << std::endl;
    std::cout << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "  -h, --help       Show this help message" << std::endl;
    std::cout << "  -o, --output     Export trigger list to CSV file (optional)" << std::endl;
    std::cout << std::endl;
    std::cout << "Example:" << std::endl;
    std::cout << "  " << program_name << " events.raw" << std::endl;
    std::cout << "  " << program_name << " events.raw -o triggers.csv" << std::endl;
}

bool exportTriggersToCSV(const std::vector<dvsense::EventTriggerIn>& triggers, 
                         const std::string& filename) {
    std::ofstream csv_file(filename);
    if (!csv_file.is_open()) {
        LOG_ERROR("Failed to create CSV file: %s", filename.c_str());
        return false;
    }
    
    // Write CSV header
    csv_file << "Index,Trigger ID,Polarity,Timestamp (us)" << std::endl;
    
    // Write trigger data
    for (size_t i = 0; i < triggers.size(); ++i) {
        csv_file << i << ","
                 << triggers[i].id << ","
                 << triggers[i].polarity << ","
                 << triggers[i].timestamp << std::endl;
    }
    
    csv_file.close();
    LOG_INFO("Successfully exported %zu triggers to %s", triggers.size(), filename.c_str());
    return true;
}

void printTriggerSummary(const std::vector<dvsense::EventTriggerIn>& triggers) {
    if (triggers.empty()) {
        std::cout << "\nNo triggers found in the file." << std::endl;
        return;
    }
    
    // Count triggers by ID
    std::map<short, int> trigger_count_by_id;
    std::map<short, std::pair<dvsense::TimeStamp, dvsense::TimeStamp>> trigger_time_range;
    
    for (const auto& trigger : triggers) {
        trigger_count_by_id[trigger.id]++;
        
        if (trigger_time_range.find(trigger.id) == trigger_time_range.end()) {
            trigger_time_range[trigger.id] = {trigger.timestamp, trigger.timestamp};
        } else {
            auto& range = trigger_time_range[trigger.id];
            if (trigger.timestamp < range.first) range.first = trigger.timestamp;
            if (trigger.timestamp > range.second) range.second = trigger.timestamp;
        }
    }
    
    std::cout << "\n========== Trigger Summary ==========" << std::endl;
    std::cout << "Total triggers: " << triggers.size() << std::endl;
    std::cout << "\nTriggers by ID:" << std::endl;
    std::cout << std::setw(10) << "ID" << std::setw(15) << "Count" 
              << std::setw(20) << "First Timestamp" << std::setw(20) << "Last Timestamp" << std::endl;
    std::cout << std::string(65, '-') << std::endl;
    
    for (const auto& [id, count] : trigger_count_by_id) {
        const auto& range = trigger_time_range[id];
        std::cout << std::setw(10) << id 
                  << std::setw(15) << count
                  << std::setw(20) << range.first
                  << std::setw(20) << range.second << std::endl;
    }
}

int main(int argc, char* argv[]) {
    // ----------------- Parse command line arguments -----------------
    
    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }
    
    std::string event_file_path;
    std::string output_csv_path;
    bool export_to_csv = false;
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            output_csv_path = argv[++i];
            export_to_csv = true;
        } else if (event_file_path.empty()) {
            event_file_path = arg;
        }
    }
    
    if (event_file_path.empty()) {
        std::cerr << "Error: No input file specified." << std::endl;
        printUsage(argv[0]);
        return 1;
    }
    
    // ----------------- Program description -----------------
    
    std::cout << "========================================" << std::endl;
    std::cout << "  DVSense File Reader Trigger Sample" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << std::endl;
    std::cout << "Event file path: " << event_file_path << std::endl;
    std::cout << std::endl;
    
    // ----------------- Load event file -----------------
    
    auto reader = std::make_unique<dvsense::RawFileReader>(event_file_path);
    
    std::cout << "Loading file..." << std::endl;
    if (!reader->loadFile()) {
        LOG_ERROR("Failed to load file: %s", event_file_path.c_str());
        return -1;
    }
    
    std::cout << "File loaded successfully!" << std::endl;
    std::cout << std::endl;
    
    // ----------------- Get file information -----------------
    
    dvsense::DvsFileInfo file_info;
    reader->getFileInfo(file_info);
    
    dvsense::TimeStamp start_ts, end_ts;
    reader->getStartTimeStamp(start_ts);
    reader->getEndTimeStamp(end_ts);
    
    uint64_t max_events = 0;
    reader->getMaxEvents(max_events);
    
    std::cout << "========== File Information ==========" << std::endl;
    std::cout << "File path:        " << event_file_path << std::endl;
    std::cout << "Resolution:       " << reader->getWidth() << "x" << reader->getHeight() << std::endl;
    std::cout << "Start timestamp:  " << start_ts << " us" << std::endl;
    std::cout << "End timestamp:    " << end_ts << " us" << std::endl;
    std::cout << "Duration:         " << (end_ts - start_ts) / 1000000.0 << " seconds" << std::endl;
    std::cout << "Total events:     " << max_events << std::endl;
    std::cout << std::endl;
    
    // ----------------- Get and display triggers -----------------
    
    std::vector<dvsense::EventTriggerIn> triggers = reader->getTriggerList();
    
    std::cout << "========== Trigger List ==========" << std::endl;
    if (triggers.empty()) {
        std::cout << "No triggers found in this file." << std::endl;
    } else {
        std::cout << "Found " << triggers.size() << " trigger(s):" << std::endl;
        std::cout << std::endl;
        std::cout << std::setw(8) << "Index" 
                  << std::setw(12) << "ID" 
                  << std::setw(12) << "Polarity" 
                  << std::setw(20) << "Timestamp (us)" << std::endl;
        std::cout << std::string(52, '-') << std::endl;
        
        // Display first 20 triggers (or all if less than 20)
        size_t display_count = std::min(triggers.size(), size_t(20));
        for (size_t i = 0; i < display_count; ++i) {
            std::cout << std::setw(8) << i
                      << std::setw(12) << triggers[i].id
                      << std::setw(12) << triggers[i].polarity
                      << std::setw(20) << triggers[i].timestamp << std::endl;
        }
        
        if (triggers.size() > 20) {
            std::cout << "... and " << (triggers.size() - 20) << " more triggers" << std::endl;
        }
        
        // Print summary
        printTriggerSummary(triggers);
        
        // Export to CSV if requested
        if (export_to_csv) {
            std::cout << std::endl;
            if (exportTriggersToCSV(triggers, output_csv_path)) {
                std::cout << "Triggers exported to: " << output_csv_path << std::endl;
            }
        }
    }
    
    std::cout << std::endl;
    std::cout << "========== Done ==========" << std::endl;
    
    return 0;
}
