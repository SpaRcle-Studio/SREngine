# Created by Monika on 15.12.2026.

# A child directory copies the flags at add_subdirectory, so changes in the function scope affect only the dependency.
# CRT and debug symbols stay the same as in the engine.
function(SR_ADD_OPTIMIZED_SUBDIRECTORY SR_SOURCE SR_BINARY)
    foreach(SR_FLAGS_VAR CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        if (MSVC)
            string(REGEX REPLACE "/RTC[1su]+" "" ${SR_FLAGS_VAR} "${${SR_FLAGS_VAR}}")
            string(REPLACE "/Od" "/O2" ${SR_FLAGS_VAR} "${${SR_FLAGS_VAR}}")
            string(REPLACE "/Ob0" "/Ob2" ${SR_FLAGS_VAR} "${${SR_FLAGS_VAR}}")
        else()
            string(APPEND ${SR_FLAGS_VAR} " -O2")
        endif()
    endforeach()

    add_subdirectory("${SR_SOURCE}" "${SR_BINARY}")
endfunction()
