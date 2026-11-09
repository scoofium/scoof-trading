
# Registers the build type `name`, for sanitizers or coverage: Debug's compile and link flags
# plus `flags`, and, for a multi-config generator, one more of the configurations it offers.
function(register_build_type name flags)
    string(TOUPPER ${name} PREFIX)
    message(STATUS "Registering build type: ${PREFIX} with flags: ${flags}")

    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if (multi_config AND NOT name IN_LIST CMAKE_CONFIGURATION_TYPES)
        list(APPEND CMAKE_CONFIGURATION_TYPES ${name})
        set(CMAKE_CONFIGURATION_TYPES "${CMAKE_CONFIGURATION_TYPES}" PARENT_SCOPE)
    endif ()

    set(c_flags "${CMAKE_C_FLAGS_DEBUG}")
    set(cxx_flags "${CMAKE_CXX_FLAGS_DEBUG}")
    if (MSVC AND flags MATCHES "/fsanitize=")
        # MSVC's sanitizers refuse the runtime checks (/RTC1) that Debug turns on.
        string(REGEX REPLACE "/RTC[1csu]*" "" c_flags "${c_flags}")
        string(REGEX REPLACE "/RTC[1csu]*" "" cxx_flags "${cxx_flags}")
    endif ()

    set(CMAKE_C_FLAGS_${PREFIX} "${c_flags} ${flags}" PARENT_SCOPE)
    set(CMAKE_CXX_FLAGS_${PREFIX} "${cxx_flags} ${flags}" PARENT_SCOPE)
    # The compile flags reach the link too, through the compiler driver, except with MSVC's
    # link.exe, which needs none of them.
    set(CMAKE_EXE_LINKER_FLAGS_${PREFIX} "${CMAKE_EXE_LINKER_FLAGS_DEBUG}" PARENT_SCOPE)
    set(CMAKE_SHARED_LINKER_FLAGS_${PREFIX} "${CMAKE_SHARED_LINKER_FLAGS_DEBUG}" PARENT_SCOPE)
    set(CMAKE_MODULE_LINKER_FLAGS_${PREFIX} "${CMAKE_MODULE_LINKER_FLAGS_DEBUG}" PARENT_SCOPE)
endfunction()

# With the MSVC ABI, CMake gives debug information only to Debug and RelWithDebInfo by
# default; the sanitizers' reports need it too.
if (NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo,Asan,Usan,Coverage>:Embedded>")
endif ()

if (MSVC)
    register_build_type(Asan "/fsanitize=address /DUSE_ASAN")
else ()
    register_build_type(Asan "-fsanitize=address -fno-omit-frame-pointer -DUSE_ASAN")
    # Undefined behaviour fails the test it happens in, rather than only printing a report.
    register_build_type(Usan "-fsanitize=undefined -fno-sanitize-recover=undefined -DUSE_USAN")
    # Coverage is Clang's source-based coverage, which counts regions and branches within
    # templates and headers, as much of the project is, and of which cmake/Coverage.cmake makes
    # one report of every test: of Clang alone.
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        register_build_type(Coverage "-fprofile-instr-generate -fcoverage-mapping")
    elseif (CMAKE_BUILD_TYPE STREQUAL "Coverage")
        message(FATAL_ERROR "The Coverage build is of Clang's source-based coverage: configure it with Clang, as the coverage preset does")
    endif ()
endif ()

option(SCOOF_WARNINGS_AS_ERRORS "Fail the build on a compiler warning in the project's own code" ON)

# Turns the compiler's warnings on for `target`, a library or program of the project's own, and
# makes them errors unless SCOOF_WARNINGS_AS_ERRORS is off (`cmake --compile-no-warning-as-error`
# turns them off for one configure, too). Only for a target that compiles something: a
# header-only library's headers are held to it by the targets that include them, which have it,
# and not passed on to whatever else does.
function(strict_build_mode target)
    if (MSVC)
        # Not warned of: padding an alignas() asks for (C4324), which is what it is written for;
        # standard functions MSVC would have replaced by its own _s ones (C4996), such as
        # std::getenv(); and unreachable code (C4702), which MSVC finds as it generates code,
        # after inlining, where /external:W0 does not reach: unoptimized, it finds it in the
        # templates of dependencies such as simdjson and Arrow, which are not this project's.
        #
        # /bigobj: Beast's WebSocket stream, unoptimized, makes more sections than an object
        # file has room for by default.
        target_compile_options(${target} PRIVATE /W4 /wd4324 /wd4702 /bigobj)
    else ()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif ()
    if (WIN32)
        # The Windows C runtime deprecates those standard functions whatever the compiler: Clang
        # with its GCC-style driver, which is not MSVC to CMake, warns of them too.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif ()
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ${SCOOF_WARNINGS_AS_ERRORS})
endfunction()
