# yaml-cpp 0.8.0, MIT; source/receipt is preserved with the backend API validation.
set(PORTBRIDGE_YAML_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.deps/openapi/yaml-cpp-f7320141120f720aecc4c32be25586e7da9eb978" CACHE PATH "Pinned yaml-cpp source")
if(NOT EXISTS "${PORTBRIDGE_YAML_ROOT}/CMakeLists.txt")
  include(FetchContent)
  FetchContent_Declare(portbridge_yaml
    URL https://codeload.github.com/jbeder/yaml-cpp/tar.gz/f7320141120f720aecc4c32be25586e7da9eb978
    URL_HASH SHA256=2fd3bf695ccc056835a70dd6d3046312cc1004e8338b8b5c91646918a27b7ef6
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_GetProperties(portbridge_yaml)
  if(NOT portbridge_yaml_POPULATED)
    FetchContent_Populate(portbridge_yaml)
  endif()
  set(PORTBRIDGE_YAML_ROOT "${portbridge_yaml_SOURCE_DIR}")
endif()
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.0 AND NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()
add_subdirectory("${PORTBRIDGE_YAML_ROOT}" "${CMAKE_BINARY_DIR}/third-party/yaml-cpp" EXCLUDE_FROM_ALL)
