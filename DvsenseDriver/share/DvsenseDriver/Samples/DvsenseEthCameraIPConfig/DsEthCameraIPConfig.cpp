/*
 * 版权所有 (c) 2024 Dvsense
 *
 * 本软件及其相关文档文件（以下简称“软件”）的所有权利均归 Dvsense 所有。
 * 未经 Dvsense 明确书面许可，任何人不得以任何形式使用、复制、修改、合并、发布、分发、转授权及/或销售本软件的副本。
 *
 * 本软件按“现状”提供，不附带任何形式的明示或暗示保证，包括但不限于适销性、适合特定目的和不侵权的保证。在任何情况下，Dvsense 均不对任何索赔、损害或其他责任负责，无论是合同行为、侵权行为还是其他行为，均与软件或使用软件有关。
 */

/*
 * Copyright (c) 2024 Dvsense
 *
 * All rights to this software and associated documentation files (hereinafter referred to as "the Software") are owned by Dvsense.
 * No one may use, reproduce, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software in any form without explicit written permission from Dvsense.
 *
 * The Software is provided "as is," without warranty of any kind, express or implied, including but not limited to the warranties of merchantability, fitness for a particular purpose, and non-infringement. In no event shall Dvsense be liable for any claim, damages, or other liability, whether in an action of contract, tort, or otherwise, arising from, out of, or in connection with the Software or the use or other dealings in the Software.
 */

#include <thread>
#include <iostream>
#include "DvsenseDriver/camera/DvsCameraManager.hpp"
#include "DvsenseBase/logging/logger.hh"
std::string safeGetLineWithDefault(const std::string &prompt, const std::string &defaultValue = "")
{
	std::cout << prompt;
	if (!defaultValue.empty())
	{
		std::cout << " [default: " << defaultValue << "]";
	}
	std::cout << ": ";

	std::string input;
	std::getline(std::cin, input); // 注意：前面用了 cin >>，需要先 ignore

	if (input.empty())
	{
		return defaultValue;
	}
	return input;
}

int main(int argc, char *argv[])
{
	const std::string short_program_desc("Eth Camera IP Config Tool.\n");
	std::cout << short_program_desc;

	// ----------------- Camera initialization -----------------
	dvsense::DvsCameraManager cameraManager;
	std::vector<dvsense::CameraDescription> camera_descs = cameraManager.getCameraDescs();
	std::vector<dvsense::CameraDescription> eth_camera_descs;

	// Print all Ethernet cameras found
	std::cout << "Found Ethernet cameras:\n";
	size_t idx = 0;
	for (const auto &cameraDesc : camera_descs)
	{
		if (cameraDesc.interfaceType == dvsense::ETH)
		{
			std::cout << "[" << idx << "] "
					  << "Manufacturer: " << cameraDesc.manufacturer
					  << ", Serial: " << cameraDesc.serial
					  << ", Current IP: " << cameraDesc.camera_ip
					  << ", Current Subnet Mask: " << cameraDesc.camera_subnet_mask
					  << ", Current Gateway: " << cameraDesc.camera_gateway
					  << std::endl;
			eth_camera_descs.push_back(cameraDesc);
			++idx;
		}
	}

	if (eth_camera_descs.empty())
	{
		std::cerr << "No Ethernet cameras found.\n";
		return -1;
	}

	size_t choice;
	while (true)
	{
		std::cout << "\nEnter camera index to configure [0-" << (eth_camera_descs.size() - 1) << "]: ";
		std::string input;
		std::getline(std::cin, input);
		if (input.empty())
		{
			std::cout << "Input cannot be empty for camera selection.\n";
			continue;
		}
		try
		{
			choice = std::stoul(input);
			if (choice < eth_camera_descs.size())
				break;
		}
		catch (...)
		{
		}
		std::cout << "Invalid input. Please enter a number between 0 and "
				  << (eth_camera_descs.size() - 1) << ".\n";
	}

	const auto &selectedCamera = eth_camera_descs[choice];

	// 获取当前配置作为默认值
	std::string defaultIP = selectedCamera.camera_ip;
	std::string defaultMask = selectedCamera.camera_subnet_mask; // 假设有 subnetMask 字段
	std::string defaultGW = selectedCamera.camera_gateway;		 // 假设有 gateway 字段

	// Step 2: Input new IP (with default)
	std::string ipStr;
	while (true)
	{
		ipStr = safeGetLineWithDefault("Enter new IP address", defaultIP);
		if (dvsense::isValidIP(ipStr))
			break;
		std::cout << "Invalid IP format. Please try again.\n";
	}

	// Step 3: Input subnet mask
	std::string maskStr;
	while (true)
	{
		maskStr = safeGetLineWithDefault("Enter subnet mask", defaultMask);
		if (dvsense::isValidIP(maskStr))
			break;
		std::cout << "Invalid subnet mask format. Please try again.\n";
	}

	// Step 4: Input gateway
	std::string gwStr;
	while (true)
	{
		gwStr = safeGetLineWithDefault("Enter gateway IP", defaultGW);
		if (dvsense::isValidIP(gwStr))
			break;
		std::cout << "Invalid gateway IP format. Please try again.\n";
	}

	// Step 5: Confirm
	std::cout << "\n--- Configuration Summary ---\n";
	std::cout << "Camera: " << selectedCamera.manufacturer << " (Serial: " << selectedCamera.serial << ")\n";
	std::cout << "New IP:       " << ipStr << "\n";
	std::cout << "Subnet Mask:  " << maskStr << "\n";
	std::cout << "Gateway:      " << gwStr << "\n";
	std::cout << "\nApply this configuration? (y/n): ";

	char confirm;
	std::cin >> confirm;
	if (confirm != 'y' && confirm != 'Y')
	{
		std::cout << "Operation cancelled.\n";
		return 0;
	}

	// Step 6: Apply
	try
	{
		dvsense::DvsCameraManager::ethCameraForceIP(
			selectedCamera,
			dvsense::stringToIP(ipStr),
			dvsense::stringToIP(maskStr), // 注意：这里假设 stringToIP 返回 uint32_t
			dvsense::stringToIP(gwStr));
		std::cout << "IP configuration applied successfully!\n";
	}
	catch (const std::exception &e)
	{
		std::cerr << "Failed to apply IP configuration: " << e.what() << "\n";
		return -1;
	}

	return 0;
}