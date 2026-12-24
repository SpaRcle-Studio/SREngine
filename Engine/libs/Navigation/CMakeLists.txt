cmake_minimum_required(VERSION 3.16)

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND NOT MSVC AND NOT ANDROID_NDK)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libc++ -std=c++20")
endif()

project(Navigation)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SR_NAVIGATION_DLL_EXPORTS "" ON)
option(SR_NAVIGATION_USE_RECAST "Navigation meshes through recastnavigation" ON)

# ----------------------------------------------------------------------------------------------------------------------
if (SR_NAVIGATION_USE_RECAST)
    message(STATUS "[SpaRcle Engine] Navigation will be using recastnavigation")

    set(RECASTNAVIGATION_DEMO OFF CACHE INTERNAL "" FORCE)
    set(RECASTNAVIGATION_TESTS OFF CACHE INTERNAL "" FORCE)
    set(RECASTNAVIGATION_EXAMPLES OFF CACHE INTERNAL "" FORCE)

    # recastnavigation requires CMake 3.1, CMake 4 refuses anything below 3.5 without this
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    SR_ADD_OPTIMIZED_SUBDIRECTORY(${CMAKE_CURRENT_SOURCE_DIR}/libs/recastnavigation ${CMAKE_CURRENT_BINARY_DIR}/libs/recastnavigation)
    unset(CMAKE_POLICY_VERSION_MINIMUM)

    set(SR_NAVIGATION_RECAST_LIBRARIES Recast Detour DetourCrowd DetourTileCache DebugUtils)

    # static libraries are linked into the shared Navigation module
    set_target_properties(${SR_NAVIGATION_RECAST_LIBRARIES} PROPERTIES POSITION_INDEPENDENT_CODE ON)

    list(APPEND SR_NAVIGATION_LINK_LIBRARIES ${SR_NAVIGATION_RECAST_LIBRARIES})
endif()
# ----------------------------------------------------------------------------------------------------------------------

SR_COMMON_GENERATE_BUILD_SOURCES(${PROJECT_SOURCE_DIR})
SR_COMMON_GET_SOURCES(Navigation)

if (SR_NAVIGATION_STATIC_LIBRARY)
    add_library(Navigation STATIC ${Navigation_SOURCES})
else()
    add_library(Navigation SHARED ${Navigation_SOURCES})
    add_library(Navigation::lib ALIAS Navigation)

    if (UNIX)
        target_compile_options(Navigation PRIVATE -fPIC)
    endif()

    SR_COPY_SHARED_MODULE_TO_EXECUTABLE_FOLDER(Navigation)
endif()

target_link_libraries(Navigation PUBLIC Utils)

SR_COPY_STATIC_LIBRARY_TO_LIBRARY_FOLDER(Navigation)

if (SR_NAVIGATION_DLL_EXPORTS)
    message("[SpaRcle Engine] Navigation will be using DLL exports")
    target_compile_definitions(Navigation PRIVATE SR_NAVIGATION_DLL_EXPORTS)
endif()

if (SR_NAVIGATION_USE_RECAST)
    target_compile_definitions(Navigation PRIVATE SR_NAVIGATION_USE_RECAST)
endif()

target_link_libraries(Navigation PRIVATE ${SR_NAVIGATION_LINK_LIBRARIES})

target_include_directories(Navigation PUBLIC inc)

if (SR_USE_PCH)
    target_compile_definitions(Navigation PUBLIC SR_USE_PCH)
    target_precompile_headers(Navigation PUBLIC ${SR_COMMON_PCH_HEADER_PATH})
endif()

get_property(SR_UTILS_INCLUDE_DIRECTORIES_CONTENT GLOBAL PROPERTY SR_UTILS_INCLUDE_DIRECTORIES)
target_include_directories(Navigation PUBLIC ${SR_UTILS_INCLUDE_DIRECTORIES_CONTENT})
