cmake_minimum_required(VERSION 3.18)
project(CMaxTracker_CUDA VERSION 1.0 LANGUAGES CXX CUDA)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 17)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

# Find packages
find_package(OpenCV REQUIRED)
find_package(CUDA REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenMP REQUIRED)

# Include directories
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
    ${OpenCV_INCLUDE_DIRS}
    "F:/Curser-weijv-1/DvsenseDriver/include"
    ${CUDA_INCLUDE_DIRS}
)

# CUDA settings
set(CMAKE_CUDA_ARCHITECTURES 86)  # RTX 3050 = SM 8.6

# Source files
set(CPP_SOURCES
    src/main_gui.cpp
    src/cmax_engine.cpp
    src/cmax_engine_opencl.cpp
    src/cmax_engine_ceres.cpp
    src/visualizer.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_impl_win32.cpp
    third_party/imgui/imgui_impl_opengl2.cpp
)

set(CUDA_SOURCES
    src/cmax_engine_cuda.cu
)

# Add executable
add_executable(CMaxTracker_CUDA ${CPP_SOURCES} ${CUDA_SOURCES})

# Set CUDA properties
set_target_properties(CMaxTracker_CUDA PROPERTIES
    CUDA_SEPARABLE_COMPILATION ON
    CUDA_RESOLVE_DEVICE_SYMBOLS ON
)

# Link libraries
target_link_libraries(CMaxTracker_CUDA
    ${OpenCV_LIBS}
    ${CUDA_LIBRARIES}
    ${CUDA_CUDART_LIBRARY}
    Threads::Threads
    OpenMP::OpenMP_CXX
    opengl32
    gdi32
    shell32
    ole32
)

# Dvsense SDK
target_link_directories(CMaxTracker_CUDA PRIVATE
    "F:/Curser-weijv-1/DvsenseDriver/lib"
)
target_link_libraries(CMaxTracker_CUDA
    optimized:DvsenseBase
    optimized:DvsenseDriver
    optimized:DvsenseHal
    debug:DvsenseBased
    debug:DvsenseDriverd
    debug:DvsenseHald
)

# Compile definitions
target_compile_definitions(CMaxTracker_CUDA PRIVATE
    USE_CUDA
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX
)

# Windows specific
if(WIN32)
    target_compile_definitions(CMaxTracker_CUDA PRIVATE _WINDOWS)
endif()
