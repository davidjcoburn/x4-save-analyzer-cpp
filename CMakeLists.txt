cmake_minimum_required(VERSION 3.20)
project(x4-analyzer-cpp CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# nlohmann_json
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

# zlib
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
    FetchContent_Declare(
        zlib
        GIT_REPOSITORY https://github.com/madler/zlib.git
        GIT_TAG v1.3.1
    )
    FetchContent_MakeAvailable(zlib)
    set(ZLIB_LIBRARIES zlibstatic)
    set(ZLIB_INCLUDE_DIRS ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
endif()

add_library(x4-analyzer-lib STATIC
    src/analyzer/utils.cpp
    src/analyzer/parser.cpp
    src/analyzer/build_map.cpp
    src/analyzer/extractor.cpp
    src/analyzer/dialog_windows.cpp
)

target_include_directories(x4-analyzer-lib
    PUBLIC src ${ZLIB_INCLUDE_DIRS}
)

target_link_libraries(x4-analyzer-lib
    PUBLIC nlohmann_json::nlohmann_json ${ZLIB_LIBRARIES}
)

if(WIN32)
    target_compile_definitions(x4-analyzer-lib PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(x4-analyzer-lib PRIVATE Ole32 Shell32 User32)
endif()

if(MSVC)
    target_compile_options(x4-analyzer-lib PRIVATE /W4 /utf-8)
else()
    target_compile_options(x4-analyzer-lib PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(x4-analyzer src/main.cpp)
target_link_libraries(x4-analyzer PRIVATE x4-analyzer-lib)
if(MSVC)
    target_compile_options(x4-analyzer PRIVATE /W4 /utf-8)
else()
    target_compile_options(x4-analyzer PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Tests
enable_testing()

add_executable(x4-analyzer-tests
    tests/main_test.cpp
    tests/utils_test.cpp
    tests/parser_test.cpp
    tests/build_map_test.cpp
)
target_link_libraries(x4-analyzer-tests PRIVATE x4-analyzer-lib)
if(MSVC)
    target_compile_options(x4-analyzer-tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(x4-analyzer-tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME x4-analyzer-tests COMMAND x4-analyzer-tests)
