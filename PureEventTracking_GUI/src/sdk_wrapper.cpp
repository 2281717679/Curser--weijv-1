#include "sdk_wrapper.h"

#include <iostream>
#include <thread>
#include <vector>
#include <chrono>

#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseHal/camera/tools/ToolInfo.h"

namespace dvs {

struct DvsCameraDriver::Impl {
    std::unique_ptr<dvsense::DvsCameraManager> manager;
    dvsense::CameraDevice camera;       // std::shared_ptr<dvsense::DvsCamera>
    EventCallback user_callback;
    std::vector<Event> batch;           // reused scratch buffer
    uint32_t callback_id = 0;
};

DvsCameraDriver::DvsCameraDriver() : impl_(std::make_unique<Impl>()) {}

DvsCameraDriver::~DvsCameraDriver() { close(); }

bool DvsCameraDriver::open(const std::string& serial) {
    impl_->manager = std::make_unique<dvsense::DvsCameraManager>();

    std::vector<dvsense::CameraDescription> descs;
    for (int attempt = 0; attempt < 30; ++attempt) {
        impl_->manager->updateCameras();
        descs = impl_->manager->getCameraDescs();
        if (!descs.empty()) break;
        std::cout << "[Camera] Waiting for a DVS camera... (" << (attempt + 1)
                  << "/30)" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    if (descs.empty()) {
        std::cerr << "[Camera] No DVS camera found. Check the USB connection and driver."
                  << std::endl;
        return false;
    }

    for (const auto& d : descs) {
        std::cout << "[Camera] Found device: " << d.manufacturer << " / " << d.product
                  << " / SN=" << d.serial << std::endl;
    }

    size_t idx = 0;
    if (!serial.empty()) {
        for (size_t i = 0; i < descs.size(); ++i) {
            if (descs[i].serial == serial) { idx = i; break; }
        }
    }

    impl_->camera = impl_->manager->openCamera(descs[idx].serial);
    if (!impl_->camera) {
        std::cerr << "[Camera] Failed to open camera: " << descs[idx].serial << std::endl;
        return false;
    }

    sensor_width_ = static_cast<int>(impl_->camera->getWidth());
    sensor_height_ = static_cast<int>(impl_->camera->getHeight());
    roi_x_ = 0;
    roi_y_ = 0;
    roi_w_ = sensor_width_;
    roi_h_ = sensor_height_;

    std::cout << "[Camera] Opened: " << descs[idx].serial << " (" << descs[idx].product
              << ") " << sensor_width_ << "x" << sensor_height_ << std::endl;
    return true;
}

void DvsCameraDriver::close() {
    if (streaming_) stopStreaming();
    if (impl_) {
        if (impl_->camera) {
            impl_->camera->stop();
            impl_->camera.reset();
        }
        impl_->manager.reset();
    }
}

bool DvsCameraDriver::configureBias(int diff_on, int diff_off, int hpf, int refr) {
    if (!impl_->camera) return false;
    auto tool = impl_->camera->getTool(dvsense::ToolType::TOOL_BIAS);
    if (tool) {
        tool->setParam("bias_diff_on", diff_on);
        tool->setParam("bias_diff_off", diff_off);
        tool->setParam("bias_hpf", hpf);
        tool->setParam("bias_refr", refr);
    }
    std::cout << "[Camera] Bias: on=" << diff_on << " off=" << diff_off
              << " hpf=" << hpf << " refr=" << refr << std::endl;
    return true;
}

void DvsCameraDriver::configureROI(int x, int y, int w, int h) {
    roi_x_ = x;
    roi_y_ = y;
    roi_w_ = w;
    roi_h_ = h;
    std::cout << "[Camera] ROI (software crop): (" << x << "," << y << ") "
              << w << "x" << h << std::endl;
}

bool DvsCameraDriver::configureEventTrailFilter(bool enable, int threshold_ms) {
    if (!impl_->camera) return false;
    auto tool = impl_->camera->getTool(dvsense::ToolType::TOOL_EVENT_TRAIL_FILTER);
    if (tool) {
        tool->setParam("enable", enable);
        tool->setParam("type", std::string("TRAIL"));
        tool->setParam("threshold", threshold_ms);
    }
    std::cout << "[Camera] Event trail filter: enable=" << (enable ? "true" : "false")
              << " threshold=" << threshold_ms << "ms" << std::endl;
    return true;
}

bool DvsCameraDriver::startStreaming(EventCallback cb) {
    if (!impl_->camera || streaming_) return false;
    impl_->user_callback = std::move(cb);

    impl_->camera->setBatchEventsNum(10000);
    impl_->callback_id = impl_->camera->addEventsStreamHandleCallback(
        [this](dvsense::Event2D* begin, dvsense::Event2D* end) {
            if (!impl_->user_callback) return;
            impl_->batch.clear();
            impl_->batch.reserve(static_cast<size_t>(end - begin));
            for (auto* it = begin; it != end; ++it) {
                const int lx = static_cast<int>(it->x) - roi_x_;
                const int ly = static_cast<int>(it->y) - roi_y_;
                if (lx < 0 || ly < 0 || lx >= roi_w_ || ly >= roi_h_) continue;
                Event e;
                e.x = static_cast<uint16_t>(lx);
                e.y = static_cast<uint16_t>(ly);
                e.polarity = it->polarity;
                e.timestamp = it->timestamp;
                impl_->batch.push_back(e);
            }
            if (!impl_->batch.empty()) {
                impl_->user_callback(impl_->batch.data(), impl_->batch.size());
            }
        });

    impl_->camera->start();
    streaming_ = true;
    std::cout << "[Camera] Streaming started." << std::endl;
    return true;
}

void DvsCameraDriver::stopStreaming() {
    if (impl_ && impl_->camera && streaming_) {
        impl_->camera->stop();
    }
    streaming_ = false;
    std::cout << "[Camera] Streaming stopped." << std::endl;
}

bool DvsCameraDriver::startRecording(const std::string& filepath) {
    if (!impl_->camera) return false;
    return impl_->camera->startRecording(filepath) == 0;
}

void DvsCameraDriver::stopRecording() {
    if (impl_ && impl_->camera) impl_->camera->stopRecording();
}

} // namespace dvs
