cmake_minimum_required(VERSION 3.10)
set(CMAKE_CXX_STANDARD 20)
add_definitions(-D NOMINMAX)
project(dvsense_eth_camera_firmware_update)

find_package(DvsenseDriver COMPONENTS Driver REQUIRED)

add_executable(${PROJECT_NAME}
    ${CMAKE_CURRENT_SOURCE_DIR}/DsEthCameraFirmwareUpdate.cpp
)
target_link_libraries(${PROJECT_NAME}
    PUBLIC
    DvsenseDriver::Driver
)