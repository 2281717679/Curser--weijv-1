#pragma once

#include <cstdint>

namespace dvs {

/**
 * DVS 事件结构
 * 与 Dvsense SDK 的 Event2D 二进制兼容
 * 使用 pack(1) 确保结构体大小为13字节，无填充
 */
#pragma pack(push, 1)
struct Event {
    uint16_t x;          // 像素 X 坐标
    uint16_t y;          // 像素 Y 坐标
    uint8_t  polarity;   // 极性: 0=OFF(变暗), 1=ON(变亮)
    uint64_t timestamp;  // 时间戳 (微秒 μs)
};
#pragma pack(pop)

static_assert(sizeof(Event) == 13, "Event must be 13 bytes");

/**
 * 运动估计结果
 */
struct MotionEstimate {
    float vx_pps;        // X方向速度 (像素/秒)
    float vy_pps;        // Y方向速度 (像素/秒)
    float variance;      // IWE 图像方差 (对比度)
    uint64_t timestamp;  // 时间戳 (该批次的最后时间)
    bool valid;          // 是否有效
    
    MotionEstimate() 
        : vx_pps(0), vy_pps(0), variance(0), 
          timestamp(0), valid(false) {}
};

/**
 * 运动样本记录
 */
struct MotionSample {
    uint64_t timestamp_us;  // 时间戳
    float time_s;          // 相对时间 (秒)
    float vx_pps;          // X速度 (px/s)
    float vy_pps;          // Y速度 (px/s)
    float speed_pps;       // 合速度 (px/s)
    float variance;        // IWE方差
    float displacement_x;  // X累积位移 (μm)
    float displacement_y;  // Y累积位移 (μm)
    int event_count;       // 该批次事件数量
};

} // namespace dvs
