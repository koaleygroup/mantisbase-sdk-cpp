cmake_minimum_required(VERSION 3.22)
project(mantisbase-sdk VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.33.0
)
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(httplib json)

add_library(mantisbase-sdk src/client.cpp)
add_library(mantisbase-sdk::mantisbase-sdk ALIAS mantisbase-sdk)
target_include_directories(mantisbase-sdk
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mantisbase-sdk PUBLIC httplib::httplib nlohmann_json::nlohmann_json)

option(MB_SDK_BUILD_TESTS "Build SDK tests" ON)
if(MB_SDK_BUILD_TESTS)
  enable_testing()
  add_executable(mantisbase_sdk_unit_tests tests/unit/test_client.cpp)
  target_link_libraries(mantisbase_sdk_unit_tests PRIVATE mantisbase-sdk)
  add_test(NAME unit COMMAND mantisbase_sdk_unit_tests)
  if(UNIX)
    add_executable(mantisbase_sdk_integration_tests tests/integration/test_live.cpp)
    target_include_directories(mantisbase_sdk_integration_tests PRIVATE tests/integration)
    target_compile_definitions(mantisbase_sdk_integration_tests PRIVATE MB_SDK_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(mantisbase_sdk_integration_tests PRIVATE mantisbase-sdk)
    add_test(NAME integration COMMAND mantisbase_sdk_integration_tests)
  endif()
endif()

include(GNUInstallDirs)
install(TARGETS mantisbase-sdk ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
