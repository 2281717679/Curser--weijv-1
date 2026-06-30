#include "raw_file_reader.h"
#include <iostream>
#include <sstream>
#include <cstring>
#include <algorithm>

namespace dvs {

// ============= RawFileReader 实现 =============

RawFileReader::RawFileReader()
    : file_size_(0), total_events_(0),
      first_timestamp_(0), last_timestamp_(0),
      is_open_(false), format_(FileFormat::UNKNOWN)
{
}

RawFileReader::~RawFileReader() {
    close();
}

bool RawFileReader::open(const std::string& filepath) {
    close();
    
    filepath_ = filepath;
    format_ = detectFormat(filepath);
    
    if (format_ == FileFormat::UNKNOWN) {
        std::cerr << "[RawFileReader] Unknown file format: " << filepath << std::endl;
        return false;
    }
    
    if (format_ == FileFormat::RAW_BINARY) {
        file_.open(filepath, std::ios::binary);
        if (!file_.is_open()) {
            std::cerr << "[RawFileReader] Cannot open file: " << filepath << std::endl;
            return false;
        }
        
        // Get file size
        file_.seekg(0, std::ios::end);
        file_size_ = static_cast<size_t>(file_.tellg());
        file_.seekg(0, std::ios::beg);
        
        // Calculate total event count
        total_events_ = file_size_ / sizeof(Event);
        
        // Read first and last event timestamps
        if (total_events_ > 0) {
            Event first_event, last_event;
            file_.read(reinterpret_cast<char*>(&first_event), sizeof(Event));
            first_timestamp_ = first_event.timestamp;
            
            file_.seekg(-static_cast<std::streamoff>(sizeof(Event)), std::ios::end);
            file_.read(reinterpret_cast<char*>(&last_event), sizeof(Event));
            last_timestamp_ = last_event.timestamp;
            
            file_.seekg(0, std::ios::beg);
        }
        
    } else if (format_ == FileFormat::CSV) {
        file_.open(filepath);
        if (!file_.is_open()) {
            std::cerr << "[RawFileReader] Cannot open file: " << filepath << std::endl;
            return false;
        }
        
        // Count lines (approximate)
        std::string line;
        total_events_ = 0;
        while (std::getline(file_, line)) {
            if (!line.empty() && line[0] != '#') {
                total_events_++;
            }
        }
        
        file_.clear();
        file_.seekg(0, std::ios::beg);
        
        // Skip header line
        std::getline(file_, line);
    }
    
    is_open_ = true;
    std::cout << "[RawFileReader] Opened: " << filepath << std::endl;
    std::cout << "[RawFileReader] Format: " << (format_ == FileFormat::RAW_BINARY ? "RAW_BINARY" : "CSV") << std::endl;
    std::cout << "[RawFileReader] Total events: " << total_events_ << std::endl;
    if (total_events_ > 0) {
        std::cout << "[RawFileReader] Time range: " << first_timestamp_ << " ~ " << last_timestamp_ 
                  << " (" << (last_timestamp_ - first_timestamp_) / 1000.0 << " ms)" << std::endl;
    }
    
    return true;
}

void RawFileReader::close() {
    if (file_.is_open()) {
        file_.close();
    }
    is_open_ = false;
}

std::vector<Event> RawFileReader::readAll() {
    if (!is_open_) {
        return {};
    }
    
    reset();
    return readEvents(total_events_);
}

std::vector<Event> RawFileReader::readEvents(size_t count) {
    if (!is_open_) {
        return {};
    }
    
    std::vector<Event> events;
    events.reserve(std::min(count, total_events_));
    
    Event event;
    for (size_t i = 0; i < count && hasMore(); ++i) {
        bool success = false;
        if (format_ == FileFormat::RAW_BINARY) {
            success = readEventBinary(event);
        } else if (format_ == FileFormat::CSV) {
            success = readEventCSV(event);
        }
        
        if (success) {
            events.push_back(event);
        }
    }
    
    return events;
}

std::vector<Event> RawFileReader::readTimeWindow(uint64_t duration_us) {
    if (!is_open_) {
        return {};
    }
    
    // Currently only supports binary format time window reading
    if (format_ != FileFormat::RAW_BINARY) {
        std::cerr << "[RawFileReader] readTimeWindow only supports RAW_BINARY format" << std::endl;
        return {};
    }
    
    std::vector<Event> window_events;
    Event first_event;
    
    // Read first event to get start time
    if (!readEventBinary(first_event)) {
        return {};
    }
    window_events.push_back(first_event);
    uint64_t start_time = first_event.timestamp;
    
    // Continue reading until time window ends
    while (hasMore()) {
        Event event;
        if (!readEventBinary(event)) break;
        
        if (event.timestamp - start_time < duration_us) {
            window_events.push_back(event);
        } else {
            // Time window ended, seek back
            auto pos = static_cast<std::streamoff>(file_.tellg()) - static_cast<std::streamoff>(sizeof(Event));
            file_.seekg(pos, std::ios::beg);
            break;
        }
    }
    
    return window_events;
}

std::vector<Event> RawFileReader::readSlidingWindow(size_t window_size, size_t step_size) {
    if (!is_open_) {
        return {};
    }
    
    std::vector<Event> window = readEvents(window_size);
    
    // Seek back for sliding window
    if (step_size < window_size && hasMore()) {
        size_t back_step = window_size - step_size;
        if (format_ == FileFormat::RAW_BINARY) {
            auto pos = static_cast<std::streamoff>(file_.tellg()) - back_step * sizeof(Event);
            file_.seekg(pos, std::ios::beg);
        }
    }
    
    return window;
}

bool RawFileReader::hasMore() {
    if (!is_open_) {
        return false;
    }
    
    if (format_ == FileFormat::RAW_BINARY) {
        return file_.good() && static_cast<size_t>(file_.tellg()) < file_size_;
    } else {
        return file_.good() && !file_.eof();
    }
}

size_t RawFileReader::getTotalEvents() const {
    return total_events_;
}

uint64_t RawFileReader::getDuration() const {
    return last_timestamp_ - first_timestamp_;
}

size_t RawFileReader::getCurrentPosition() {
    if (!is_open_ || format_ != FileFormat::RAW_BINARY) {
        return 0;
    }
    return static_cast<size_t>(file_.tellg()) / sizeof(Event);
}

void RawFileReader::reset() {
    if (!is_open_) {
        return;
    }
    
    file_.clear();
    file_.seekg(0, std::ios::beg);
    
    // CSV format needs to skip header line
    if (format_ == FileFormat::CSV) {
        std::string line;
        std::getline(file_, line);
    }
}

std::string RawFileReader::getInfo() const {
    std::stringstream ss;
    ss << "File: " << filepath_ << "\n";
    ss << "Format: " << (format_ == FileFormat::RAW_BINARY ? "RAW_BINARY" : "CSV") << "\n";
    ss << "Total events: " << total_events_ << "\n";
    ss << "Time range: " << first_timestamp_ << " ~ " << last_timestamp_ << " us\n";
    ss << "Duration: " << getDuration() / 1000.0 << " ms\n";
    return ss.str();
}

RawFileReader::FileFormat RawFileReader::detectFormat(const std::string& filepath) {
    // Always detect by reading file header (most reliable)
    std::ifstream test(filepath, std::ios::binary);
    if (!test.is_open()) {
        return FileFormat::UNKNOWN;
    }
    
    char header[200];
    test.read(header, sizeof(header));
    size_t bytes_read = static_cast<size_t>(test.gcount());
    test.close();
    
    // Check if it starts with text content (comment % or numbers)
    // Dvsense .raw files are text format starting with "% camera..."
    for (size_t i = 0; i < bytes_read; ++i) {
        char c = header[i];
        // Skip whitespace at beginning
        if (i < 10 && (c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
            continue;
        }
        // If starts with % or printable ASCII (text), it's CSV/text format
        if (c == '%' || (c >= 32 && c <= 126)) {
            // Additional check: look for comma separator pattern
            for (size_t j = i; j < std::min(bytes_read, i + 100); ++j) {
                if (header[j] == ',' || header[j] == ' ' || header[j] == '\t') {
                    return FileFormat::CSV;
                }
            }
        }
        break;
    }
    
    // Check for binary format: look for non-printable characters
    int printable_count = 0;
    int non_printable_count = 0;
    for (size_t i = 0; i < bytes_read; ++i) {
        unsigned char c = static_cast<unsigned char>(header[i]);
        if ((c >= 32 && c <= 126) || c == '\t' || c == '\n' || c == '\r') {
            printable_count++;
        } else {
            non_printable_count++;
        }
    }
    
    // If significant non-printable content, it's binary
    if (non_printable_count > printable_count / 2) {
        return FileFormat::RAW_BINARY;
    }
    
    return FileFormat::CSV;
}

bool RawFileReader::readEventBinary(Event& event) {
    if (!file_.read(reinterpret_cast<char*>(&event), sizeof(Event))) {
        return false;
    }
    return true;
}

bool RawFileReader::readEventCSV(Event& event) {
    std::string line;
    if (!std::getline(file_, line) || line.empty()) {
        return false;
    }
    
    return parseCSVLine(line, event);
}

bool RawFileReader::parseCSVLine(const std::string& line, Event& event) {
    std::stringstream ss(line);
    std::string token;
    
    try {
        // x coordinate
        std::getline(ss, token, ',');
        event.x = static_cast<uint16_t>(std::stoi(token));
        
        // y coordinate
        std::getline(ss, token, ',');
        event.y = static_cast<uint16_t>(std::stoi(token));
        
        // polarity
        std::getline(ss, token, ',');
        event.polarity = static_cast<uint8_t>(std::stoi(token));
        
        // timestamp
        std::getline(ss, token, ',');
        event.timestamp = static_cast<uint64_t>(std::stoull(token));
        
        return true;
    } catch (...) {
        return false;
    }
}

// ============= BatchProcessor 实现 =============

BatchProcessor::BatchProcessor(const std::vector<Event>& events,
                               size_t batch_size,
                               size_t batch_time_us)
    : events_(events), batch_size_(batch_size), batch_time_us_(batch_time_us),
      current_index_(0), batch_count_(0)
{
    // Calculate approximate batch count
    if (!events_.empty()) {
        uint64_t duration = events_.back().timestamp - events_.front().timestamp;
        batch_count_ = duration / batch_time_us + 1;
    }
}

std::vector<Event> BatchProcessor::getNextBatch() {
    if (current_index_ >= events_.size()) {
        return {};
    }
    
    std::vector<Event> batch;
    batch.reserve(batch_size_);
    
    uint64_t start_time = events_[current_index_].timestamp;
    size_t count = 0;
    
    while (current_index_ < events_.size() && count < batch_size_) {
        const auto& e = events_[current_index_];
        
        // Condition 1: event count reaches batch_size_
        // Condition 2: time window reaches batch_time_us_
        if (count >= batch_size_ || 
            (count > 0 && e.timestamp - start_time >= batch_time_us_)) {
            break;
        }
        
        batch.push_back(e);
        current_index_++;
        count++;
    }
    
    return batch;
}

bool BatchProcessor::hasMore() const {
    return current_index_ < events_.size();
}

size_t BatchProcessor::getTotalBatches() const {
    return batch_count_;
}

size_t BatchProcessor::getCurrentBatch() const {
    return current_index_ / batch_size_;
}

void BatchProcessor::reset() {
    current_index_ = 0;
}

} // namespace dvs
