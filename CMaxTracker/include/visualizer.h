#pragma once

#include "dvs_event.h"
#include <opencv2/core.hpp>
#include <deque>

namespace viz {

/**
 * 可视化器
 * 
 * 提供三个显示窗口:
 * 1. Raw Events: 原始事件流可视化
 * 2. CMax IWE: 扭曲事件图像 (Contrast Maximization 结果)
 * 3. Data Analysis: 速度-时间曲线和位移-时间曲线
 */
class Visualizer {
public:
    Visualizer(int img_width, int img_height);
    
    /**
     * 更新原始事件显示
     * 
     * @param events 当前批次事件
     * @param decay_factor 衰减因子 (0-1, 越小衰减越快)
     */
    void updateRawEvents(const std::vector<dvs::Event>& events, 
                         float decay_factor = 0.95f);
    
    /**
     * 更新 IWE 显示
     * 
     * @param iwe_image IWE 图像 (CV_32F 或 CV_8UC3)
     * @param vx 当前 X 速度
     * @param vy 当前 Y 速度
     * @param variance 当前方差
     */
    void updateIWE(const cv::Mat& iwe_image, 
                   float vx, float vy, float variance);
    
    /**
     * 更新运动数据
     * 
     * @param sample 运动样本
     */
    void updateMotionData(const dvs::MotionSample& sample);
    
    /**
     * 渲染所有窗口
     * 
     * @return 按键值 (27=ESC 退出)
     */
    int render();
    
    /**
     * 保存当前帧为图像文件
     * 
     * @param prefix 文件名前缀
     */
    void saveFrames(const std::string& prefix);
    
    /**
     * 清空历史数据
     */
    void clearHistory();
    
    /**
     * 设置显示参数
     */
    void setScaleFactor(float scale_um_per_px);
    void setSpeedRange(float min_speed, float max_speed);

private:
    // 图像尺寸
    int W_, H_;
    
    // 显示参数
    float scale_um_per_px_;
    float speed_min_, speed_max_;
    
    // 原始事件画布
    cv::Mat raw_canvas_;
    
    // IWE 显示图像
    cv::Mat iwe_display_;
    
    // 历史数据（用于绘制曲线）
    std::deque<dvs::MotionSample> history_;
    static constexpr size_t MAX_HISTORY = 1000;
    
    // 窗口名称
    static constexpr const char* WIN_RAW = "Window 1: Raw Events";
    static constexpr const char* WIN_IWE = "Window 2: CMax IWE";
    static constexpr const char* WIN_DATA = "Window 3: Data Analysis";
    
    // 渲染各个窗口
    void renderRawEvents();
    void renderIWE(float vx, float vy, float variance);
    void renderDataAnalysis();
    
    // 绘制曲线 - 5画面布局
    void drawSpeedCurve(cv::Mat& canvas, const cv::Rect& roi);        // 速度曲线（可选）
    void drawXDisplacementCurve(cv::Mat& canvas, const cv::Rect& roi); // X轴位移
    void drawYDisplacementCurve(cv::Mat& canvas, const cv::Rect& roi);   // Y轴位移
    void drawTrajectory(cv::Mat& canvas, const cv::Rect& roi);         // 总轨迹
};

} // namespace viz
