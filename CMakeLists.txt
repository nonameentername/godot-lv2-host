cmake_minimum_required(VERSION 3.15)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)

set(VCPKG_FEATURE_FLAGS versions)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/vcpkg/triplets")
    list(APPEND VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_SOURCE_DIR}/platform/vcpkg/triplets")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/vcpkg/ports")
    list(APPEND VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/vcpkg/ports")
endif()
set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/modules/vcpkg/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")

if(OSXCROSS_TARGET)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
        set(VCPKG_TARGET_TRIPLET "x64-osxcross")
        set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/platform/osxcross/osx-x64.cmake")
    elseif(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
        set(VCPKG_TARGET_TRIPLET "arm64-osxcross")
        set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/platform/osxcross/osx-arm64.cmake")
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "MinGW" AND UNIX)
    set(VCPKG_TARGET_TRIPLET "x64-mingw-static")
    set(VCPKG_INSTALL_OPTIONS "--allow-unsupported")
    set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/modules/vcpkg/scripts/toolchains/mingw.cmake")
    set(VCPKG_CMAKE_SYSTEM_NAME MinGW)
    set(VCPKG_TARGET_ARCHITECTURE x64)
elseif(UNIX AND NOT APPLE)
    set(VCPKG_TARGET_TRIPLET "x64-linux")
endif()

project(godot-lv2-host VERSION 0.1.0 LANGUAGES C CXX)

file(WRITE "${CMAKE_BINARY_DIR}/.gdignore" "")

message(STATUS "VCPKG_TARGET_TRIPLET: ${VCPKG_TARGET_TRIPLET}")
message(STATUS "CMAKE_TOOLCHAIN_FILE: ${CMAKE_TOOLCHAIN_FILE}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN TRUE)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(ENABLE_ASAN "Enable AddressSanitizer (address,undefined)" OFF)
option(LV2_HOST_BUILD_TESTS "Build self-contained simple LV2 test plugin" ON)

find_package(audio-plugin-host CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LILV REQUIRED IMPORTED_TARGET lilv-0)

add_library(audio_plugin_host_lv2 SHARED
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lv2_host.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lv2_host.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lv2_backend.cpp
)

set_target_properties(audio_plugin_host_lv2 PROPERTIES
    OUTPUT_NAME "audio_plugin_host_lv2"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/backends"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/backends"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

target_include_directories(audio_plugin_host_lv2 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(audio_plugin_host_lv2 PRIVATE
    audio-plugin-host::backend-headers
    PkgConfig::LILV
)

if(UNIX AND NOT APPLE)
    target_link_libraries(audio_plugin_host_lv2 PRIVATE ${CMAKE_DL_LIBS})
elseif(APPLE)
    target_link_libraries(audio_plugin_host_lv2 PRIVATE objc)
endif()

if(MINGW)
    set_target_properties(audio_plugin_host_lv2 PROPERTIES PREFIX "")
    target_link_options(audio_plugin_host_lv2 PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if(LV2_HOST_BUILD_TESTS)
    set(SIMPLE_LV2_BUNDLE_DIR "${CMAKE_BINARY_DIR}/tests/simple_plugin.lv2")
    if(WIN32 OR MINGW)
        set(SIMPLE_LV2_SUFFIX ".dll")
    elseif(APPLE)
        set(SIMPLE_LV2_SUFFIX ".dylib")
    else()
        set(SIMPLE_LV2_SUFFIX ".so")
    endif()
    set(SIMPLE_LV2_BINARY "simple_plugin${SIMPLE_LV2_SUFFIX}")

    add_library(simple_plugin MODULE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/simple_plugin/simple_plugin.c
    )
    target_include_directories(simple_plugin PRIVATE ${LILV_INCLUDE_DIRS})
    if(UNIX AND NOT APPLE)
        target_link_libraries(simple_plugin PRIVATE m)
    endif()
    set_target_properties(simple_plugin PROPERTIES
        PREFIX ""
        OUTPUT_NAME "simple_plugin"
        SUFFIX "${SIMPLE_LV2_SUFFIX}"
        LIBRARY_OUTPUT_DIRECTORY "${SIMPLE_LV2_BUNDLE_DIR}"
        RUNTIME_OUTPUT_DIRECTORY "${SIMPLE_LV2_BUNDLE_DIR}"
    )
    if(MINGW)
        target_link_options(simple_plugin PRIVATE -static -static-libgcc)
    endif()

    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/simple_plugin/manifest.ttl.in
        ${SIMPLE_LV2_BUNDLE_DIR}/manifest.ttl
        @ONLY
    )
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/simple_plugin/simple_plugin.ttl
        ${SIMPLE_LV2_BUNDLE_DIR}/simple_plugin.ttl
        COPYONLY
    )
endif()

if(ENABLE_ASAN AND UNIX)
    message(STATUS "Building with AddressSanitizer instrumentation")
    target_compile_options(audio_plugin_host_lv2 PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
    target_link_options(audio_plugin_host_lv2 PRIVATE -fsanitize=address)
endif()
