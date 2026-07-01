#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace dvs {

// Internal event representation, decoupled from the SDK type.
struct Event {
    uint16_t x = 0;
    uint16_t y = 0;
    uint8_t  polarity = 0;   // 0 = OFF (decrease), 1 = ON (increase)
    uint64_t timestamp = 0;  // microseconds
};

using EventCallback = std::function<void(const Event*, size_t count)>;

// Thin wrapper around the Dvsense camera SDK.
// ROI is applied as a software crop so it works on every sensor model.
class DvsCameraDriver {
public:
    DvsCameraDriver();
    ~DvsCameraDriver();

    DvsCameraDriver(const DvsCameraDriver&) = delete;
    DvsCameraDriver& operator=(const DvsCameraDriver&) = delete;

    bool open(const std::string& serial = "");
    void close();

    bool configureBias(int diff_on, int diff_off, int hpf, int refr);
    // Software ROI crop. Events outside the window are dropped and the
    // remaining coordinates are remapped to the [0, w) x [0, h) range.
    void configureROI(int x, int y, int w, int h);
    bool configureEventTrailFilter(bool enable, int threshold_ms = 5);

    bool startStreaming(EventCallback cb);
    void stopStreaming();

    bool startRecording(const std::string& filepath);
    void stopRecording();

    int sensorWidth() const { return sensor_width_; }
    int sensorHeight() const { return sensor_height_; }
    int roiWidth() const { return roi_w_; }
    int roiHeight() const { return roi_h_; }
    bool isStreaming() const { return streaming_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    int sensor_width_ = 1280;
    int sensor_height_ = 720;
    int roi_x_ = 0;
    int roi_y_ = 0;
    int roi_w_ = 1280;
    int roi_h_ = 720;
    bool streaming_ = false;
};

} // namespace dvs
