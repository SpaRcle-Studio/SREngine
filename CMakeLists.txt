cmake_minimum_required(VERSION 3.16...3.16.2)
cmake_policy(SET CMP0074 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0175 OLD)

message(STATUS "[SpaRcle Engine] Starting SpaRcle Engine CMake...")

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND NOT MSVC AND NOT ANDROID_NDK)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libc++ -std=c++20")
endif()

# Очистим все пути vcpkg, которые CMake может видеть
set(CMAKE_PREFIX_PATH "" CACHE PATH "Override vcpkg paths")
set(CMAKE_PROGRAM_PATH "" CACHE PATH "")
set(CMAKE_FIND_ROOT_PATH "" CACHE PATH "")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SR_CI_BUILD "Build in CI mode" OFF)

project(SREngine VERSION 1.0.0 LANGUAGES CXX DESCRIPTION "SpaRcle Engine - cross-platform 2D/3D game engine in C++.")

set_property(GLOBAL PROPERTY SR_ENGINE_VERSION_PROPERTY ${PROJECT_VERSION})
set_property(GLOBAL PROPERTY SR_ENGINE_MAJOR_VERSION_PROPERTY ${PROJECT_VERSION_MAJOR})
set_property(GLOBAL PROPERTY SR_ENGINE_MINOR_VERSION_PROPERTY ${PROJECT_VERSION_MINOR})
set_property(GLOBAL PROPERTY SR_ENGINE_PATCH_VERSION_PROPERTY ${PROJECT_VERSION_PATCH})

add_definitions(-DSR_ENGINE_MAJOR_VERSION=${PROJECT_VERSION_MAJOR})
add_definitions(-DSR_ENGINE_MINOR_VERSION=${PROJECT_VERSION_MINOR})
add_definitions(-DSR_ENGINE_PATCH_VERSION=${PROJECT_VERSION_PATCH})

if(DEFINED ENV{GITHUB_REF_NAME} AND NOT "$ENV{GITHUB_REF_NAME}" STREQUAL "")
    set(SR_ENGINE_BRANCH "$ENV{GITHUB_REF_NAME}")
elseif(NOT DEFINED SR_ENGINE_BRANCH OR "${SR_ENGINE_BRANCH}" STREQUAL "")
    set(SR_ENGINE_BRANCH "local")
endif()
add_compile_definitions(SR_ENGINE_BRANCH="${SR_ENGINE_BRANCH}")

set(SR_ENGINE_EXTENDED_NAME ON)

if (EMSCRIPTEN)
    set(SR_EMSCRIPTEN ON)
    add_definitions(-DSR_EMSCRIPTEN)

    if (SR_EMSCRIPTEN_USE_PTHREADS)
        add_compile_options(-sUSE_PTHREADS=1)
        add_link_options(-sUSE_PTHREADS=1)
        add_definitions(-DSR_THREADS_ALLOWED)
    endif()
    add_link_options(-sASSERTIONS=1)

    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} --use-port=emdawnwebgpu")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} --use-port=emdawnwebgpu")

    message(STATUS "[SpaRcle Engine] Emscripten build mode enabled")
else()
    set(SR_EMSCRIPTEN OFF)
    add_definitions(-DSR_THREADS_ALLOWED)
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(STATUS "[SpaRcle Engine] Architecture is 64-bit")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(STATUS "[SpaRcle Engine] Architecture is 32-bit")
endif()

message(STATUS "[SpaRcle Engine] Host system: ${CMAKE_HOST_SYSTEM_NAME}")

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(SR_HOST_SYSTEM_WINDOWS ON)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(SR_HOST_SYSTEM_LINUX ON)
    set(SR_HOST_SYSTEM_UNIX ON)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(SR_HOST_SYSTEM_MAC ON)
    set(SR_HOST_SYSTEM_UNIX ON)
else()
    message(FATAL_ERROR "[SpaRcle Engine] Unsupported host system!")
endif()

if (NOT SR_EMSCRIPTEN AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "[SpaRcle Engine] SpaRcle Engine supports only x64 systems!")
endif()

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(SR_BUILD_DEBUG_MODE ON)
    message(STATUS "[SpaRcle Engine] Debug build mode enabled")
else()
    set(SR_BUILD_DEBUG_MODE OFF)
    message(STATUS "[SpaRcle Engine] Release build mode enabled")
endif()

include(Engine/cmake/WindowsSDK.cmake)

if (MSVC)
    get_filename_component(SR_MSVC_COMPILER_PATH "${CMAKE_CXX_COMPILER}" ABSOLUTE)
    message(STATUS "[SpaRcle Engine] MSVC compiler path: ${SR_MSVC_COMPILER_PATH}")
    add_definitions(-DSR_MSVC_COMPILER_PATH="${SR_MSVC_COMPILER_PATH}")

    find_windows_sdk(SR_WINDOWS_SDK_DIR)
    find_latest_windows_sdk_version(SR_WINDOWS_SDK_VERSION)

    if (SR_WINDOWS_SDK_VERSION_FORCE)
        set(SR_WINDOWS_SDK_VERSION ${SR_WINDOWS_SDK_VERSION_FORCE})
        message(STATUS "[SpaRcle Engine] Windows SDK version forced to ${SR_WINDOWS_SDK_VERSION}")
    endif()

    message(STATUS "[SpaRcle Engine] Windows SDK path is ${SR_WINDOWS_SDK_DIR}")
    message(STATUS "[SpaRcle Engine] Windows SDK version is ${SR_WINDOWS_SDK_VERSION}")

    add_definitions(-DSR_WINDOWS_SDK_DIR="${SR_WINDOWS_SDK_DIR}")
    add_definitions(-DSR_WINDOWS_SDK_VERSION="${SR_WINDOWS_SDK_VERSION}")
endif()

if (WIN32)
    set(SR_ENGINE_PLATFORM "Windows")
elseif(EMSCRIPTEN)
    set(SR_ENGINE_PLATFORM "Emscripten")
elseif(ANDROID_NDK)
    set(SR_ENGINE_PLATFORM "Android")
elseif(UNIX)
    set(SR_ENGINE_PLATFORM "Linux")
else()
    message(FATAL_ERROR "[SpaRcle Engine] Unsupported platform")
endif()

message(STATUS "[SpaRcle Engine] Current platform is ${SR_ENGINE_PLATFORM}")
message(STATUS "[SpaRcle Engine] Cmake version is ${CMAKE_VERSION}")

set(SR_CMAKE_ROOT_BUILD_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
set(SR_CMAKE_ROOT_SOURCE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set(SR_CMAKE_VENV_DIRECTORY "${SR_CMAKE_ROOT_SOURCE_DIRECTORY}/.venv")
set(SR_CMAKE_RESOURCES_DIRECTORY "${SR_CMAKE_ROOT_SOURCE_DIRECTORY}/Resources")

message(STATUS "[SpaRcle Engine] Root build directory is ${SR_CMAKE_ROOT_BUILD_DIRECTORY}")
message(STATUS "[SpaRcle Engine] Root source directory is ${SR_CMAKE_ROOT_SOURCE_DIRECTORY}")
message(STATUS "[SpaRcle Engine] Venv directory is ${SR_CMAKE_VENV_DIRECTORY}")
message(STATUS "[SpaRcle Engine] Resources directory is ${SR_CMAKE_RESOURCES_DIRECTORY}")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (ANDROID_NDK)
    set(SR_EXECUTABLE_NAME "sparcle")
else()
    set(SR_EXECUTABLE_DIR "${SR_CMAKE_ROOT_BUILD_DIRECTORY}/Bin")
    set(SR_EXECUTABLE_NAME "SREngine")
endif()

set(SR_OUTPUT_LIBRARY_DIR "${SR_CMAKE_ROOT_BUILD_DIRECTORY}/Lib")

#set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fcoroutines-ts")
#set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MTd")

add_definitions(
    -DSR_ICU
    -DSR_CXX_20
)

if (NOT SR_EMSCRIPTEN AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_definitions(-DSR_SUPPORT_PARALLEL)
endif()

if (ANDROID_NDK)
    add_compile_options(-Wno-c++20-attribute-extensions)
    add_definitions(-Wno-c++20-attribute-extensions)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-c++20-attribute-extensions")
else()
    if (UNIX)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -w -Wno-deprecated -fPIC")
    endif()

    if (UNIX AND SR_BUILD_DEBUG_MODE)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-pie -no-pie -g3")
    endif()
endif()

if (WIN32)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DNOMINMAX")
endif()

# Детерминированные вычисления должны совпадать между платформами:
# clang/gcc по умолчанию сливают a * b + c в FMA там, где он есть (ARM64), MSVC с /fp:precise - нет
if (NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

option(SR_MSVC_EMBEDDED_DEBUG_INFO "Use /Z7 instead of /Zi to avoid shared PDB contention in parallel builds" ON)

if (MSVC AND SR_MSVC_EMBEDDED_DEBUG_INFO)
    foreach(SR_FLAGS_VAR CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG CMAKE_C_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_RELWITHDEBINFO)
        string(REPLACE "/Zi" "/Z7" ${SR_FLAGS_VAR} "${${SR_FLAGS_VAR}}")
    endforeach()
    message(STATUS "[SpaRcle Engine] MSVC debug information is embedded into object files (/Z7)")
endif()

if (SR_DISABLE_EXCEPTIONS)
    # TODO: not working
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-exceptions")
        message(STATUS "[SpaRcle Engine] Using GNU compiler: -fno-exceptions enabled")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /EHs")
        message(STATUS "[SpaRcle Engine] Using MSVC compiler: /EHs enabled")
    else()
        message(WARNING "[SpaRcle Engine] Unknown compiler, exceptions handling settings may not be correct")
    endif()
endif()

option(EVO_VULKAN_TRACY_GPU_PROFILER "Enable Tracy Vulkan GPU profiling" ON)

if (NOT SR_EMSCRIPTEN)
    set(SR_TRACY_ENABLE ON)
else()
    set(SR_TRACY_ENABLE OFF)
endif()

set(SR_PHYSICS_USE_BULLET3 OFF)
set(SR_PHYSICS_USE_BOX2D OFF)
set(EVO_VULKAN_STATIC_LIBRARY ON)
set(SR_ICU ON)

include(Engine/cmake/ModularBuild.cmake)

set(CMAKE_BUILD_PARALLEL_LEVEL 0)

set(CMAKE_SHARED_LINKER_FLAGS_CHECKED "")
set(CMAKE_SHARED_LINKER_FLAGS_PROFILE "")
set(CMAKE_EXE_LINKER_FLAGS_PROFILE "")
set(CMAKE_EXE_LINKER_FLAGS_CHECKED "")

add_subdirectory(Engine)

if (EXISTS ${SR_CMAKE_RESOURCES_DIRECTORY}/CMakeLists.txt)
    message(STATUS "[SpaRcle Engine] Adding Resources subdirectory")
    add_subdirectory(${SR_CMAKE_RESOURCES_DIRECTORY})
else()
    message(STATUS "[SpaRcle Engine] Resources subdirectory not found")
endif()
