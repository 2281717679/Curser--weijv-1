/*
 * Copyright (c) 2024 Dvsense
 *
 * All rights to this software and associated documentation files (hereinafter referred to as "the Software") are owned by Dvsense.
 * No one may use, reproduce, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software in any form without explicit written permission from Dvsense.
 *
 * The Software is provided "as is," without warranty of any kind, express or implied, including but not limited to the warranties of merchantability, fitness for a particular purpose, and non-infringement. In no event shall Dvsense be liable for any claim, damages, or other liability, whether in an action of contract, tort or otherwise, arising from, out of or in connection with the Software or the use or other dealings in the Software.
 */

#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <sstream>
#include <atomic>
// for strncpy_s
#include <cstring>
#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseDriver/camera/DvsCamera.hpp"
#include "DvsenseHal/interface/EthInterface.h"
#include "DvsenseHal/Protocol/DvsenseGigEVision.h"
#include "DvsenseBase/logging/logger.hh"

namespace {
std::string uint32ToIP(uint32_t ip) {
    return std::to_string((ip >> 0) & 0xFF) + "." +
           std::to_string((ip >> 8) & 0xFF) + "." +
           std::to_string((ip >> 16) & 0xFF) + "." +
           std::to_string((ip >> 24) & 0xFF);
}

uint32_t stringToIP(const std::string& ip_str) {
    if (ip_str.empty()) return 0;
    
    uint32_t result = 0;
    int part = 0;
    int shift = 0;
    for (char c : ip_str) {
        if (c == '.') {
            result |= (part << shift);
            shift += 8;
            part = 0;
        } else if (c >= '0' && c <= '9') {
            part = part * 10 + (c - '0');
        }
    }
    result |= (part << shift);
    return result;
}

void trimString(std::string& str) {
    size_t start = str.find_first_not_of(" \t\n\r");
    size_t end = str.find_last_not_of(" \t\n\r");
    if (start == std::string::npos) {
        str = "";
        return;
    }
    str = str.substr(start, end - start + 1);
}

std::string mac64ToString(uint64_t mac64) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(12) << mac64;
    return oss.str();
}

bool parseMAC(const std::string& mac_str, uint64_t& mac64) {
    std::string s = mac_str;
    trimString(s);
    
    // Remove common separators
    for (char& c : s) {
        if (c == ':' || c == '-' || c == '.') c = ' ';
    }
    
    std::istringstream iss(s);
    uint64_t value = 0;
    if (!(iss >> std::hex >> value)) {
        return false;
    }
    
    mac64 = value;
    return true;
}

// Portable safe strncpy replacement for platforms that don't provide strncpy_s
void safe_strncpy(char* dest, size_t destSize, const char* src) {
    if (dest == nullptr || destSize == 0) return;
    std::strncpy(dest, src ? src : "", destSize - 1);
    dest[destSize - 1] = '\0';
}
}

void printDeviceParameters(const dvsense::GvcpDeviceParameters& params, const dvsense::CameraDescription& camDesc) {
    dvsense::GvcpDeviceParameters p = params;
    
    // Clean up string fields
    for (size_t i = 0; i < 32; i++) {
        if (p.manufacturer_name[i] < 32 || p.manufacturer_name[i] > 126) p.manufacturer_name[i] = '\0';
        if (p.model_name[i] < 32 || p.model_name[i] > 126) p.model_name[i] = '\0';
        if (p.device_version[i] < 32 || p.device_version[i] > 126) p.device_version[i] = '\0';
    }
    for (size_t i = 0; i < 16; i++) {
        if (p.serial_number[i] < 32 || p.serial_number[i] > 126) p.serial_number[i] = '\0';
        if (p.user_defined_name[i] < 32 || p.user_defined_name[i] > 126) p.user_defined_name[i] = '\0';
    }
    for (size_t i = 0; i < 48; i++) {
        if (p.manufacturer_specific_information[i] < 32 || p.manufacturer_specific_information[i] > 126) 
            p.manufacturer_specific_information[i] = '\0';
    }
    
    std::cout << "\n========== Current Device Parameters ==========\n\n";
    
    std::cout << "--- Device Information (from discovery) ---\n";
    std::cout << "  Serial Number:              [" << camDesc.serial << "]\n";
    std::cout << "  Manufacturer:               [" << camDesc.manufacturer << "]\n";
    std::cout << "  Product:                    [" << camDesc.product << "]\n";
    std::cout << "  Firmware Version:           [" << camDesc.firmware_version << "]\n";
    std::cout << "  MAC Address:                [" << mac64ToString(camDesc.mac64) << "]\n";
    std::cout << "  IP Address:                 [" << camDesc.camera_ip << "]\n";

    std::cout << "\n--- Current Values ---\n";
    std::cout << "  User Defined Name:          " << p.user_defined_name << "\n";
    const uint64_t params_mac64 = (static_cast<uint64_t>(static_cast<uint16_t>(p.device_mac_high)) << 32) |
                                 static_cast<uint64_t>(static_cast<uint32_t>(p.device_mac_low));
    std::cout << "  MAC Address:                " << mac64ToString(params_mac64) << "\n";
    std::cout << "  IP Address:                 " << camDesc.camera_ip << "\n";
    std::cout << "  Subnet Mask:               " << camDesc.camera_subnet_mask << "\n";
    std::cout << "  Default Gateway:           " << camDesc.camera_gateway << "\n";
    std::cout << "  Manufacturer Name:         " << params.manufacturer_name << "\n";
    std::cout << "  Device Version:            " << params.device_version << "\n";

    std::cout << "\n==============================================\n";
}

std::string promptParameter(const std::string& name, const std::string& currentValue, bool isOptional = true) {
    std::cout << "  " << name << ": [" << currentValue << "]\n";
    if (isOptional) {
        std::cout << "    Enter new value (or press Enter to keep current): ";
    } else {
        std::cout << "    Enter new value: ";
    }
    std::string input;
    std::getline(std::cin, input);
    trimString(input);
    return input;
}

int main(int argc, char* argv[])
{
    std::cout << "====================================================\n";
    std::cout << "    DVSense Eth Camera Factory Parameters Tool\n";
    std::cout << "====================================================\n";
    std::cout << "  Configure device information: serial number,\n";
    std::cout << "  MAC address, IP, device version, etc.\n";
    std::cout << "====================================================\n\n";

    dvsense::DvsCameraManager cameraManager;
    std::vector<dvsense::CameraDescription> camera_descs = cameraManager.getCameraDescs();
    std::vector<dvsense::CameraDescription> eth_camera_descs;

    std::cout << "Found Ethernet cameras:\n";
    size_t idx = 0;
    for (const auto& cameraDesc : camera_descs) {
        if (cameraDesc.interfaceType == dvsense::ETH) {
            std::cout << "[" << idx << "] "
                      << "Manufacturer: " << cameraDesc.manufacturer
                      << ", Serial: " << cameraDesc.serial
                      << ", IP: " << cameraDesc.camera_ip
                      << ", Subnet: " << cameraDesc.camera_subnet_mask
                      << ", Gateway: " << cameraDesc.camera_gateway
                      << std::endl;
            eth_camera_descs.push_back(cameraDesc);
            ++idx;
        }
    }

    if (eth_camera_descs.empty()) {
        std::cerr << "No Ethernet cameras found.\n";
        return -1;
    }

    size_t choice = 0;
    if (eth_camera_descs.size() > 1) {
        std::cout << "\nEnter camera index [0-" << (eth_camera_descs.size() - 1) << "]: ";
        std::string input;
        std::getline(std::cin, input);
        if (!input.empty()) {
            choice = std::stoul(input);
        }
    }

    auto& selectedCamera = eth_camera_descs[choice];
    std::cout << "\nSelected camera: " << selectedCamera.serial << "\n";




    // Initialize with defaults from discovery
    dvsense::GvcpDeviceParameters params = {0};
    params.spec_version_major = 1;
    params.spec_version_minor = 0;
    params.device_mode = 0;
    params.ip_config_options = 0x00040003;
    params.ip_config_current = 0x00040003;
    params.current_ip = stringToIP("192.168.33.34");
    params.current_subnet_mask = stringToIP("255.255.255.0");
    params.default_gateway = stringToIP("192.168.33.1");

    uint64_t mac64 = selectedCamera.mac64;
    // MAC from discovery
    uint16_t mac_high = static_cast<uint16_t>((mac64 >> 32) & 0xFFFF);
    uint32_t mac_low = static_cast<uint32_t>(mac64 & 0xFFFFFFFF);
    params.device_mac_high = mac_high;
    params.device_mac_low = mac_low;
    
    // Try to use discovery info for strings
    // Safely copy and ensure null-termination
    safe_strncpy(params.manufacturer_name, sizeof(params.manufacturer_name), "DVSense");
    safe_strncpy(params.serial_number, sizeof(params.serial_number), selectedCamera.serial.c_str());
    safe_strncpy(params.device_version, sizeof(params.device_version), "v1.0.0");

    printDeviceParameters(params, selectedCamera);

    std::cout << "\n===== Modify Parameters =====\n";
    std::cout << "Leave empty and press Enter to keep current value.\n\n";

    std::string input;

    // Device Information
    std::cout << "--- Device Information ---\n";
    
    input = promptParameter("User serial num", std::string(params.serial_number, 16));
    if (!input.empty()) {
    memset(params.serial_number, 0, 16);
    safe_strncpy(params.serial_number, sizeof(params.serial_number), input.c_str());
    }

    // Network Configuration
    std::cout << "\n--- Network Configuration ---\n";
    
    input = promptParameter("MAC Address (e.g., 001122334455)", mac64ToString(selectedCamera.mac64));
    if (!input.empty()) {
        uint64_t new_mac64 = 0;
        if (parseMAC(input, new_mac64)) {
            params.device_mac_high = static_cast<uint16_t>((new_mac64 >> 32) & 0xFFFF);
            params.device_mac_low = static_cast<uint32_t>(new_mac64 & 0xFFFFFFFF);
        } else {
            std::cerr << "Invalid MAC address format, keeping current.\n";
        }
    }

    std::cout << "\n--- Confirmation ---\n";
    printDeviceParameters(params, selectedCamera);

    std::cout << "Write parameters to camera? (y/n): ";

    // Read a full line for confirmation to avoid leftover-input / newline issues
    std::string confirmLine;
    if (!std::getline(std::cin, confirmLine) || confirmLine.empty()) {
        // If the first getline reads an empty line (previous operations may have left a '\n'), try once more
        if (!std::getline(std::cin, confirmLine)) confirmLine.clear();
    }
    trimString(confirmLine);
    char confirm = confirmLine.empty() ? 'n' : confirmLine[0];
    if (confirm != 'y' && confirm != 'Y') {
        std::cout << "Operation cancelled.\n";
        return 0;
    }

    try {
        parseMAC("0050c258c100", mac64);
        selectedCamera.mac64 = mac64;
        selectedCamera.camera_ip = "192.168.9.99"; // camera default IP before factory programming
        auto ethInterface = dvsense::EthInterface::createEthInterface(selectedCamera);
        if (!ethInterface) {
            std::cerr << "Failed to create EthInterface.\n";
            return -1;
        }

        std::cout << "\nWriting device parameters...\n";
        if (ethInterface->writeDeviceParameters(params)) {
            std::cout << "Device parameters written successfully!\n";
        } else {
            std::cerr << "Failed to write device parameters.\n";
            return -1;
        }

        std::cout << "\n====================================================\n";
        std::cout << "  Parameters written successfully!\n";
        std::cout << "====================================================\n";

        if (params.current_ip != stringToIP(selectedCamera.camera_ip)) {
            std::cout << "\nWarning: IP address was changed.\n";
            std::cout << "New IP: " << uint32ToIP(params.current_ip) << "\n";
            std::cout << "You may need to reconnect with the new IP.\n";
        }

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return -1;
    }

    std::cout << "\nDone.\n";
    return 0;
}
