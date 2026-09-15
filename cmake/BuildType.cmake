
# Register new build types for sanitizers and coverage
function(register_build_type name flags)
    string(TOUPPER ${name} PREFIX)
    message(STATUS "Registering build type: ${PREFIX} with flags: ${flags}")
    # Add the sanitizer configuration type
    list(APPEND CMAKE_CONFIGURATION_TYPES "${name}")

    # Set the flags for the sanitizer
    set(CMAKE_C_FLAGS_${PREFIX} "${CMAKE_C_FLAGS_DEBUG} ${flags}" PARENT_SCOPE)
    set(CMAKE_CXX_FLAGS_${PREFIX} "${CMAKE_CXX_FLAGS_DEBUG} ${flags}" PARENT_SCOPE)
endfunction()

if (MSVC)
    register_build_type(Asan "/fsanitize=address /DUSE_ASAN")
    set(EXTRA_BUILD_TYPES Usan)
else()
    register_build_type(Asan "-fsanitize=address -DUSE_ASAN")
    register_build_type(Usan "-fsanitize=undefined -DUSE_USAN")
    set(EXTRA_BUILD_TYPES Usan Asan)
endif()

function(strict_build_mode target)
    get_target_property(target_type ${target} TYPE)
    if(target_type STREQUAL "INTERFACE_LIBRARY")
        set(scope INTERFACE)
    else()
        set(scope PRIVATE)
    endif()

    if (MSVC)
        target_compile_options(${target} ${scope} /W4 /WX)
    else()
        target_compile_options(${target} ${scope} -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()
