/*
 * Sample to reset a fusion camera into different modes.
 * Usage:
 *   DvsenseSyncResetLoaderSample.exe
 *   The program will guide you through the process interactively.
 */

#include <iostream>
#include <string>
#include <memory>
#include <limits>
#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseBase/logging/logger.hh"

int main(int argc, char *argv[])
{
    std::string target_serial;
    int mode;

    std::cout << "==========================================" << std::endl;
    std::cout << "DVSense Fusion Camera Reset Tool" << std::endl;
    std::cout << "==========================================" << std::endl;

    // Initialize camera manager
    dvsense::DvsCameraManager camera_manager;
    std::vector<dvsense::CameraDescription> camera_descs = camera_manager.getCameraDescs();
    if (camera_descs.empty())
    {
        LOG_ERROR("No cameras found.");
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        return 1;
    }

    // Filter fusion cameras
    std::vector<dvsense::CameraDescription> fusion_cameras;
    for (const auto &desc : camera_descs)
    {
        // Check if it's a fusion camera
        // Fusion cameras typically have product names containing "Fusion" or "DVSync"
        if (desc.product.find("DVSync") != std::string::npos)
        {
            fusion_cameras.push_back(desc);
        }
    }

    if (fusion_cameras.empty())
    {
        LOG_ERROR("No fusion cameras found.");
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        return 1;
    }

    // Let user select a camera
    std::cout << "\nFound fusion cameras:" << std::endl;
    for (size_t i = 0; i < fusion_cameras.size(); ++i)
    {
        const auto &desc = fusion_cameras[i];
        std::cout << "[" << i + 1 << "] " 
                  << "Product: " << desc.product << ", "
                  << "Serial: " << desc.serial << std::endl;
    }

    size_t selection;
    while (true)
    {
        std::cout << "\nSelect camera (enter number): ";
        std::cin >> selection;

        if (std::cin.fail())
        {
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
            std::cout << "Invalid input. Please enter a number." << std::endl;
            continue;
        }

        if (selection < 1 || selection > fusion_cameras.size())
        {
            std::cout << "Invalid selection. Please enter a number between 1 and " << fusion_cameras.size() << "." << std::endl;
            continue;
        }

        break;
    }

    target_serial = fusion_cameras[selection - 1].serial;
    std::cout << "Selected camera: " << fusion_cameras[selection - 1].product << " (" << target_serial << ")" << std::endl;

    // Let user select reset mode
    std::cout << "\nSelect reset mode:" << std::endl;
    std::cout << "[0] No change" << std::endl;
    std::cout << "[1] Reset to loader mode (for firmware update)" << std::endl;
    std::cout << "[2] Normal reset" << std::endl;

    while (true)
    {
        std::cout << "\nEnter mode number: ";
        if (!(std::cin >> mode))
        {
            std::cin.clear();
            std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
            std::cout << "Invalid input. Please enter a number." << std::endl;
            continue;
        }

        if (mode < 0 || mode > 2)
        {
            std::cout << "Invalid mode. Please enter 0, 1, or 2." << std::endl;
            continue;
        }

        break;
    }

    // Print selected mode
    std::cout << "\nSelected mode: ";
    switch (mode)
    {
    case 0:
        std::cout << "No change" << std::endl;
        break;
    case 1:
        std::cout << "Reset to loader mode (for firmware update)" << std::endl;
        break;
    case 2:
        std::cout << "Normal reset" << std::endl;
        break;
    }

    // Confirm operation
    std::cout << "\n==========================================" << std::endl;
    std::cout << "Operation Summary:" << std::endl;
    std::cout << "Camera: " << fusion_cameras[selection - 1].product << " (" << target_serial << ")" << std::endl;
    std::cout << "Mode: ";
    switch (mode)
    {
    case 0:
        std::cout << "No change" << std::endl;
        break;
    case 1:
        std::cout << "Reset to loader mode" << std::endl;
        break;
    case 2:
        std::cout << "Normal reset" << std::endl;
        break;
    }
    std::cout << "==========================================" << std::endl;

    char confirm;
    std::cout << "\nProceed with reset? (y/n): ";
    std::cin >> confirm;
    if (confirm != 'y' && confirm != 'Y')
    {
        std::cout << "Operation cancelled." << std::endl;
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        std::cin.get();
        return 0;
    }

    // Open fusion camera
    std::cout << "\nOpening camera..." << std::endl;
    auto fusion_cam = camera_manager.openFusionCamera(target_serial);
    if (!fusion_cam)
    {
        LOG_ERROR("Failed to open fusion camera: %s", target_serial.c_str());
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        std::cin.get();
        return 1;
    }

    std::cout << "Camera opened successfully." << std::endl;

    // Get TOOL_APS_CTRL tool
    std::cout << "Getting APS control tool..." << std::endl;
    auto aps_ctrl_tool = fusion_cam->getTool(dvsense::ToolType::TOOL_APS_CTRL);
    if (!aps_ctrl_tool)
    {
        LOG_ERROR("Failed to get TOOL_APS_CTRL tool.");
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        std::cin.get();
        return 1;
    }

    std::cout << "APS control tool obtained successfully." << std::endl;

    // Set camera_reset mode
    std::cout << "Setting reset mode..." << std::endl;
    try
    {
        aps_ctrl_tool->setParam("camera_reset", static_cast<int>(mode));
        std::cout << "Reset mode set successfully." << std::endl;
        fusion_cam->stop();
        fusion_cam.reset();
        // Print mode description
        switch (mode)
        {
        case 0:
            std::cout << "Mode 0: No change applied." << std::endl;
            break;
        case 1:
            std::cout << "Mode 1: Camera reset to loader mode for firmware update." << std::endl;
            break;
        case 2:
            std::cout << "Mode 2: Camera reset normally." << std::endl;
            break;
        }
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("Failed to set camera_reset mode: %s", e.what());
        std::cout << "Error: Failed to set reset mode." << std::endl;
        std::cout << "Press Enter to exit...";
        std::cin.ignore();
        std::cin.get();
        return 1;
    }

    std::cout << "\n==========================================" << std::endl;
    std::cout << "Operation completed successfully!" << std::endl;
    std::cout << "==========================================" << std::endl;
    std::cout << "\nPress Enter to exit...";
    std::cin.ignore();
    std::cin.get();
    return 0;
}
