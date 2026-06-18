/*
 * 版权所有 (c) 2024 Dvsense
 *
 * 本软件及其相关文档文件（以下简称"软件"）的所有权利均归 Dvsense 所有。
 * 未经 Dvsense 明确书面许可，任何人不得以任何形式使用、复制、修改、合并、发布、分发、转授权及/或销售本软件的副本。
 *
 * 本软件按"现状"提供，不附带任何形式的明示或暗示保证，包括但不限于适销性、适合特定目的和不侵权的保证。在任何情况下，Dvsense 均不对任何索赔、损害或其他责任负责，无论是合同行为、侵权行为还是其他行为，均与软件或使用软件有关。
 */

/*
 * Copyright (c) 2024 Dvsense
 *
 * All rights to this software and associated documentation files (hereinafter referred to as "the Software") are owned by Dvsense.
 * No one may use, reproduce, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software in any form without explicit written permission from Dvsense.
 *
 * The Software is provided "as is," without warranty of any kind, express or implied, including but not limited to the warranties of merchantability, fitness for a particular purpose, and non-infringement. In no event shall Dvsense be liable for any claim, damages, or other liability, whether in an action of contract, tort, or otherwise, arising from, out of, or in connection with the Software or the use or other dealings in the Software.
 */

#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseBase/logging/logger.hh"
#include <iostream>
#include <cstdint>
#include <string>

int main(int argc, char* argv[]) {

    // ----------------- Program description -----------------

    const std::string short_program_desc(
        "Tool to update firmware of DVSense Ethernet camera, using the SDK driver API.\n");
    std::string long_program_desc(short_program_desc +
        "Usage: DsEthCameraFirmwareUpdate <firmware_file_path> \n");

    if (argc < 2 || argc > 3 || std::string(argv[1]) == "-h" || std::string(argv[1]) == "--help") {
        std::cout << "Usage: " << argv[0] << " <firmware_file_path>" << std::endl;
        std::cout << "Example: " << argv[0] << " C:\\path\\to\\firmware\\v1.0.0.bin" << std::endl << std::endl;
        std::cout << long_program_desc << std::endl;
        return 0;
    }

    std::string firmware_path = argv[1];
    uint32_t start_addr = 0;
    if (argc == 3) {
        try {
            size_t parsed_len = 0;
            unsigned long parsed = std::stoul(argv[2], &parsed_len, 0);
            if (parsed_len != std::string(argv[2]).size() || parsed > 0xFFFFFFFFul) {
                std::cerr << "Invalid start_addr: " << argv[2] << std::endl;
                return 1;
            }
            start_addr = static_cast<uint32_t>(parsed);
        } catch (const std::exception&) {
            std::cerr << "Invalid start_addr: " << argv[2] << std::endl;
            return 1;
        }
    }

    std::cout << "Firmware update tool started." << std::endl;
    std::cout << "Firmware file path: " << firmware_path << std::endl;
    std::cout << "Start address: 0x" << std::hex << start_addr << std::dec << std::endl;

    // ----------------- Camera initialization -----------------
    dvsense::DvsCameraManager cameraManager;
    dvsense::CameraDevice camera;

    bool firmware_updated = false;

    // Find and open Ethernet camera
    std::vector<dvsense::CameraDescription> camera_descs = cameraManager.getCameraDescs();
    dvsense::CameraDescription eth_camera_desc;
    bool found_eth_camera = false;

    // Print all cameras found
    for (auto& cameraDesc : camera_descs) {
        LOG_INFO("Camera found: %s : %s", cameraDesc.manufacturer.c_str(), cameraDesc.serial.c_str());
        if(cameraDesc.interfaceType == dvsense::ETH) {
            eth_camera_desc = cameraDesc;
            found_eth_camera = true;
            LOG_INFO("Ethernet camera found: %s", cameraDesc.serial.c_str());
            break;
        }
    }

    if (found_eth_camera) {
        // Open the Ethernet camera
        camera = cameraManager.openCamera(eth_camera_desc.serial);
        if (camera) {
            LOG_INFO("Camera open success.");
            
            // Update firmware
            LOG_INFO("Starting firmware update...");
            LOG_INFO("This process may take several minutes. Please do not disconnect the camera.");
            
            if(camera->updateCameraFirmware(firmware_path, start_addr)) {
                LOG_INFO("Camera firmware update success.");
                firmware_updated = true;
            } else {
                LOG_ERROR("Camera firmware update failed.");
            }
            
            // Close camera
            camera.reset();
            LOG_INFO("Camera closed.");
        } else {
            LOG_ERROR("Failed to open Ethernet camera.");
        }
    } else {
        LOG_ERROR("No Ethernet camera found.");
    }

    if (firmware_updated) {
        std::cout << "\nFirmware update completed successfully!" << std::endl;
        std::cout << "Please restart the camera to apply the new firmware." << std::endl;
    } else {
        std::cout << "\nFirmware update failed!" << std::endl;
        std::cout << "Please check the firmware file path and try again." << std::endl;
    }

    return firmware_updated ? 0 : 1;
}
