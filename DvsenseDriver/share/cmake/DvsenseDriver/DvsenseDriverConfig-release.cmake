#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "DvsenseDriver::Base" for configuration "Release"
set_property(TARGET DvsenseDriver::Base APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(DvsenseDriver::Base PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/DvsenseBase.lib"
  IMPORTED_LINK_DEPENDENT_LIBRARIES_RELEASE "spdlog::spdlog"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/DvsenseBase.dll"
  )

list(APPEND _cmake_import_check_targets DvsenseDriver::Base )
list(APPEND _cmake_import_check_files_for_DvsenseDriver::Base "${_IMPORT_PREFIX}/lib/DvsenseBase.lib" "${_IMPORT_PREFIX}/bin/DvsenseBase.dll" )

# Import target "DvsenseDriver::Hal" for configuration "Release"
set_property(TARGET DvsenseDriver::Hal APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(DvsenseDriver::Hal PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/DvsenseHal.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/DvsenseHal.dll"
  )

list(APPEND _cmake_import_check_targets DvsenseDriver::Hal )
list(APPEND _cmake_import_check_files_for_DvsenseDriver::Hal "${_IMPORT_PREFIX}/lib/DvsenseHal.lib" "${_IMPORT_PREFIX}/bin/DvsenseHal.dll" )

# Import target "DvsenseDriver::Driver" for configuration "Release"
set_property(TARGET DvsenseDriver::Driver APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(DvsenseDriver::Driver PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/DvsenseDriver.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/DvsenseDriver.dll"
  )

list(APPEND _cmake_import_check_targets DvsenseDriver::Driver )
list(APPEND _cmake_import_check_files_for_DvsenseDriver::Driver "${_IMPORT_PREFIX}/lib/DvsenseDriver.lib" "${_IMPORT_PREFIX}/bin/DvsenseDriver.dll" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
