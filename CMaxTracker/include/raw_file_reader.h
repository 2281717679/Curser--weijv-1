#pragma once

#include "dvs_event.h"
#include <vector>
#include <string>
#include <fstream>

namespace dvs {

/**
 * DVS 原始数据文件读取器
 * 
 * 支持的格式:
 * 1. 原始二进制格式 (.raw): 连续的事件结构体
 *    - 每个事件 13 字节 (x:2, y:2, polarity:1, timestamp:8)
 * 
 * 2. CSV 格式 (.csv): 文本格式
 *    - 每行: x,y,polarity,timestamp
 * 
 * 3. AEDAT 格式 (.aedat): iniVation/DV 相机格式
 *    - 需要特殊解析
 */
class RawFileReader {
public:
    RawFileReader();
    ~RawFileReader();
    
    /**
     * 打开文件
     * @param filepath 文件路径
     * @return 是否成功
     */
    bool open(const std::string& filepath);
    
    /**
     * 关闭文件
     */
    void close();
    
    /**
     * 读取所有事件
     * @return 事件数组
     */
    std::vector<Event> readAll();
    
    /**
     * 读取指定数量的事件
     * @param count 事件数量
     * @return 事件数组
     */
    std::vector<Event> readEvents(size_t count);
    
    /**
     * 读取指定时间窗口内的事件
     * @param duration_us 时间窗口长度 (微秒)
     * @return 事件数组
     */
    std::vector<Event> readTimeWindow(uint64_t duration_us);
    
    /**
     * 滑动窗口读取（用于实时模拟）
     * @param window_size 窗口内事件数量
     * @param step_size 滑动步数
     * @return 事件数组
     */
    std::vector<Event> readSlidingWindow(size_t window_size, size_t step_size);
    
    /**
     * 检查是否还有数据
     */
    bool hasMore();
    
    /**
     * 获取文件总事件数（估计）
     */
    size_t getTotalEvents() const;
    
    /**
     * 获取文件时长（微秒）
     */
    uint64_t getDuration() const;
    
    /**
     * 获取当前读取位置
     */
    size_t getCurrentPosition();
    
    /**
     * 重置到文件开头
     */
    void reset();
    
    /**
     * 获取文件信息
     */
    std::string getInfo() const;

private:
    std::ifstream file_;
    std::string filepath_;
    size_t file_size_;
    size_t total_events_;
    uint64_t first_timestamp_;
    uint64_t last_timestamp_;
    bool is_open_;
    
    // 检测文件格式
    enum class FileFormat {
        RAW_BINARY,  // 原始二进制格式
        CSV,         // CSV 文本格式
        UNKNOWN      // 未知格式
    } format_;
    
    FileFormat detectFormat(const std::string& filepath);
    
    // 读取单个事件（不同格式）
    bool readEventBinary(Event& event);
    bool readEventCSV(Event& event);
    
    // 解析 CSV 行
    bool parseCSVLine(const std::string& line, Event& event);
};

/**
 * 批量数据处理器
 * 将事件流分割成批次，模拟实时处理
 */
class BatchProcessor {
public:
    BatchProcessor(const std::vector<Event>& events,
                   size_t batch_size = 5000,
                   size_t batch_time_us = 10000);
    
    /**
     * 获取下一批次事件
     * @return 事件数组，空表示结束
     */
    std::vector<Event> getNextBatch();
    
    /**
     * 检查是否还有更多批次
     */
    bool hasMore() const;
    
    /**
     * 获取总批次数
     */
    size_t getTotalBatches() const;
    
    /**
     * 获取当前批次索引
     */
    size_t getCurrentBatch() const;
    
    /**
     * 重置到开头
     */
    void reset();

private:
    const std::vector<Event>& events_;
    size_t batch_size_;
    size_t batch_time_us_;
    size_t current_index_;
    size_t batch_count_;
};

} // namespace dvs
