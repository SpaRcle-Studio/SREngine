if (ANDROID_NDK)
    add_compile_options(-femulated-tls)
    add_link_options(-femulated-tls)
endif()

set(SR_UTILS_DLL_EXPORTS ON CACHE INTERNAL "" FORCE)

if (EMSCRIPTEN)
    set(SR_RENDER_USE_VULKAN OFF CACHE INTERNAL "" FORCE)
else()
    include(cmake/VulkanSDK.cmake)
    set(SR_RENDER_USE_VULKAN ON CACHE INTERNAL "" FORCE)
    add_definitions(-DSR_USE_VULKAN)
endif()

if (SR_TRACY_ENABLE AND EVO_VULKAN_TRACY_GPU_PROFILER AND SR_RENDER_USE_VULKAN)
    add_definitions(-DEVO_VULKAN_TRACY_GPU_PROFILER)
endif()

if (SR_TRACY_ENABLE)
    add_definitions(
        -DSR_TRACY_ENABLE
        -DTRACY_ON_DEMAND
        -DTRACY_ENABLE
    )
endif()

option(SR_ENGINE_DLL_EXPORTS "" ON)
option(SR_ENGINE_EXPLICIT_DLL_EXPORTS "Require explicit API exports on Windows and Linux" ON)

set(CORE_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR})
if (SR_ENGINE_EXPLICIT_DLL_EXPORTS)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF)
else()
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

SET(CMAKE_FIND_PACKAGE_SORT_ORDER NATURAL)
SET(CMAKE_FIND_PACKAGE_SORT_DIRECTION DEC)

if (ANDROID_NDK)
    if (${ANDROID_ABI} STREQUAL "x86_64")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mlzcnt -mpopcnt")
    endif()

    add_definitions(
        -D_LIBCPP_ENABLE_CXX17_REMOVED_FEATURES
    )
endif()

if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang")
    set(CMAKE_SHARED_LIBRARY_CREATE_CXX_FLAGS "${CMAKE_SHARED_LIBRARY_CREATE_CXX_FLAGS} -undefined dynamic_lookup")
endif()

if (MINGW)
else()
    if (ANDROID_NDK)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wcomment -Wno-comment -Woverloaded-virtual -Wno-everything -Wmissing-braces -Wunused-private-field -Wno-unused-private-field")
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wcomment -Wno-comment -Woverloaded-virtual -Wno-everything -Wmissing-braces -Wunused-private-field -Wno-unused-private-field")
    else()
        if (MSVC)
            set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /bigobj /utf-8")
        else ()
            add_compile_options(-fexec-charset=UTF-8)
        endif ()
    endif()
endif()

set(SR_ENGINE_USE_RESOURCE_EMBEDDER OFF)
if (SR_ENGINE_USE_RESOURCE_EMBEDDER AND NOT SR_ENGINE_FLATPAK_BUILD AND NOT ANDROID_NDK)
    include(libs/Utils/cmake/ResourceEmbedder.cmake)

    AddEmbedResource("${CMAKE_SOURCE_DIR}/Resources/Engine/Configs/Threads.sras")

    if (WIN32)
        AddEmbedResource("${CMAKE_SOURCE_DIR}/Resources/Engine/Utilities/git2.exe")
        AddEmbedResource("${CMAKE_SOURCE_DIR}/Resources/Engine/Utilities/vswhere.exe")
    elseif (UNIX)
        AddEmbedResource("${CMAKE_SOURCE_DIR}/Resources/Engine/Utilities/git2")
    endif()

    EmbedResources("${CMAKE_CURRENT_BINARY_DIR}/libs/Utils/include/Utils" "Resources" ${EMBED_RESOURCES_LIST})

    set(SR_COMMON_EMBED_RESOURCES ON)
else()
    message(STATUS "[SpaRcle Engine] Resource embedder disabled")
endif()

if (EMSCRIPTEN)
    set(SR_COMMON_GIT_METADATA OFF CACHE INTERNAL "" FORCE)
else()
    set(SR_COMMON_GIT_METADATA ON CACHE INTERNAL "" FORCE)
endif()

if (SR_COMMON_GIT_METADATA)
    add_compile_definitions(SR_COMMON_GIT_METADATA)
    message(STATUS "[SpaRcle Engine] Git metadata will be embedded in the build")
endif()

include(${CORE_ROOT_DIR}/cmake/OptimizedDependency.cmake)

message(STATUS "[SpaRcle Engine] Configuring Utils module")
add_subdirectory(libs/Utils)

SRUseAssimpIfPossible(Engine)

if (NOT SR_COMMON_USE_CLANG_EMULATION)
    set(SR_PHYSICS_USE_PHYSX ON)
else()
    set(SR_PHYSICS_USE_PHYSX OFF)
    message(STATUS "[SpaRcle Engine] PhysX is disabled because Clang emulation is used")
endif()

message(STATUS "[SpaRcle Engine] Configuring ImmediateGUI module")
add_subdirectory(libs/ImmediateGUI)
message(STATUS "[SpaRcle Engine] Configuring Audio module")
add_subdirectory(libs/Audio)
message(STATUS "[SpaRcle Engine] Configuring Physics module")
add_subdirectory(libs/Physics)
message(STATUS "[SpaRcle Engine] Configuring Navigation module")
add_subdirectory(libs/Navigation)
message(STATUS "[SpaRcle Engine] Configuring Graphics module")
add_subdirectory(libs/Graphics)
message(STATUS "[SpaRcle Engine] Configuring Scripting module")
add_subdirectory(libs/Scripting)

SR_COMMON_GENERATE_BUILD_SOURCES(${PROJECT_SOURCE_DIR})
SR_COMMON_GET_SOURCES(Engine)

if (SR_ENGINE_STATIC_LIBRARY)
    add_library(Engine STATIC ${Engine_SOURCES})
else()
    add_library(Engine SHARED ${Engine_SOURCES})
    add_library(Engine::lib ALIAS Engine)

    if (UNIX)
        target_compile_options(Graphics PRIVATE -fPIC)
    endif()

    SR_COPY_SHARED_MODULE_TO_EXECUTABLE_FOLDER(Engine)
endif()

if (SR_HOST_SYSTEM_LINUX)
    target_compile_options(Engine PRIVATE -Ulinux)
endif()

SR_COPY_STATIC_LIBRARY_TO_LIBRARY_FOLDER(Engine)

if (SR_ENGINE_DLL_EXPORTS)
    message(STATUS "[SpaRcle Engine] Engine will be using DLL exports")
    target_compile_definitions(Engine PRIVATE SR_ENGINE_DLL_EXPORTS)
endif()

list(APPEND SR_CORE_LINK_LIBRARIES Utils)
list(APPEND SR_CORE_LINK_LIBRARIES Physics)
list(APPEND SR_CORE_LINK_LIBRARIES Navigation)
list(APPEND SR_CORE_LINK_LIBRARIES Graphics)
list(APPEND SR_CORE_LINK_LIBRARIES Audio)
list(APPEND SR_CORE_LINK_LIBRARIES Scripting)
list(APPEND SR_CORE_LINK_LIBRARIES ImmediateGUI)

target_link_libraries(Engine PUBLIC ${SR_CORE_LINK_LIBRARIES})

if (SR_COMMON_GIT_METADATA)
    target_link_libraries(Engine PRIVATE cmake_git_version_tracking)
endif()

include(${CORE_ROOT_DIR}/cmake/TextureTools.cmake)

target_include_directories(Engine PUBLIC ${CORE_ROOT_DIR}/inc)

target_include_directories(Engine PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(Engine PUBLIC ${SR_CMAKE_ROOT_BUILD_DIRECTORY}/Codegen)
target_include_directories(Engine PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/Utils/include)
target_include_directories(Engine PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/Utils/libs/assimp/include)

target_include_directories(Engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Utils/libs)
target_include_directories(Engine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Utils/libs/assimp/include)

set_target_properties(Engine PROPERTIES
    BUILD_RPATH "\$ORIGIN"
    INSTALL_RPATH "\$ORIGIN"
)
