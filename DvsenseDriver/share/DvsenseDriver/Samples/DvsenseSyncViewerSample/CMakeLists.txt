cmake_minimum_required(VERSION 3.10)
set(CMAKE_CXX_STANDARD 20)
add_definitions(-D NOMINMAX)
project(dvsense_fusion_sync_viewer)

find_package(DvsenseDriver COMPONENTS Driver REQUIRED)
find_package( OpenCV REQUIRED )

add_executable(dvsense_fusion_sync_viewer
    ${CMAKE_CURRENT_SOURCE_DIR}/DVSyncViewer.cpp
)

include_directories( ${OpenCV_INCLUDE_DIRS} )

target_link_libraries(dvsense_fusion_sync_viewer
    PUBLIC
    DvsenseDriver::Driver
    ${OpenCV_LIBS}
)