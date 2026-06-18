project(dvsense_file_reader_trigger_sample)

add_executable(dvsense_file_reader_trigger_sample
    ${CMAKE_CURRENT_SOURCE_DIR}/DsFileReaderTriggerSample.cpp
)

target_link_libraries(dvsense_file_reader_trigger_sample
    PRIVATE
        DvsenseDriver
        DvsenseHal
        DvsenseBase
        ${FFMPEG_LIBRARIES}
)

target_include_directories(dvsense_file_reader_trigger_sample
    PRIVATE
        ${FFMPEG_INCLUDE_DIRS}
)

# Copy the executable to the bin directory
set_target_properties(dvsense_file_reader_trigger_sample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
