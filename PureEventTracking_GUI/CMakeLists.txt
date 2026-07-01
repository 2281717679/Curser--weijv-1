cmake_minimum_required(VERSION 3.16)
project(PureEventTrackingGUI VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_definitions(-DNOMINMAX)

set(OPENCV_DIR    "F:/Curser-weijv-1/opencv/build"           CACHE PATH "OpenCV install directory")
set(DVSENSE_ROOT  "F:/Curser-weijv-1/DvsenseDriver"         CACHE PATH "Dvsense SDK root directory")

set(OpenCV_DIR "${OPENCV_DIR}/x64/vc16/lib")
find_package(OpenCV 4.5 REQUIRED)

set(DvsenseDriver_DIR "${DVSENSE_ROOT}/share/cmake/DvsenseDriver")
find_package(DvsenseDriver COMPONENTS Driver REQUIRED)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")

set(CORE_SOURCES
    src/sdk_wrapper.cpp
    src/feature_tracker.cpp
    src/motion_analyzer.cpp
    src/plot_renderer.cpp
    src/post_analysis.cpp
)

set(GUI_SOURCES
    src/main_gui.cpp
    src/gui_app.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_impl_win32.cpp
    ${IMGUI_DIR}/imgui_impl_opengl2.cpp
)

add_executable(PureEventTrack_GUI WIN32
    ${CORE_SOURCES}
    ${GUI_SOURCES}
)

target_compile_options(PureEventTrack_GUI PRIVATE /utf-8)

target_include_directories(PureEventTrack_GUI PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${IMGUI_DIR}
    ${DVSENSE_ROOT}/include
    ${OpenCV_INCLUDE_DIRS}
    ${OPENCV_DIR}/include
)

target_link_libraries(PureEventTrack_GUI PRIVATE
    optimized "${OPENCV_DIR}/x64/vc16/lib/opencv_world4120.lib"
    debug     "${OPENCV_DIR}/x64/vc16/lib/opencv_world4120d.lib"
    DvsenseDriver::Driver
    opengl32
)

add_custom_command(TARGET PureEventTrack_GUI POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${DVSENSE_ROOT}/bin" "$<TARGET_FILE_DIR:PureEventTrack_GUI>"
    COMMENT "Copying Dvsense runtime DLLs")

add_custom_command(TARGET PureEventTrack_GUI POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${OPENCV_DIR}/x64/vc16/bin/opencv_world4120.dll"
        "$<TARGET_FILE_DIR:PureEventTrack_GUI>"
    COMMENT "Copying OpenCV runtime DLL")

set_target_properties(PureEventTrack_GUI PROPERTIES
    OUTPUT_NAME "PureEventTrack_GUI"
)

install(TARGETS PureEventTrack_GUI DESTINATION bin)
