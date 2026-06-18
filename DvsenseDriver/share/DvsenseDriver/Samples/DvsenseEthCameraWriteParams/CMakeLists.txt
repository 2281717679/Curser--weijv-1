project(dvsense_eth_camera_write_params)

add_executable(dvsense_eth_camera_write_params
    ${CMAKE_CURRENT_SOURCE_DIR}/DsEthCameraWriteParams.cpp
)

target_link_libraries(dvsense_eth_camera_write_params
    PRIVATE
        DvsenseDriver
        DvsenseHal
        DvsenseBase
)

set_target_properties(dvsense_eth_camera_write_params PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
