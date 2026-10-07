# Link-time optimization for every target, ours and the fetched dependencies alike, in the
# optimized build types. Include it before any target is made: targets take it when they are.
option(SCOOF_LTO "Build Release and RelWithDebInfo with link-time optimization" ON)

if (SCOOF_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT LTO_SUPPORTED OUTPUT LTO_OUTPUT LANGUAGES CXX)
    if (LTO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
    else ()
        message(WARNING "The toolchain cannot do link-time optimization; building without it: ${LTO_OUTPUT}")
    endif ()
endif ()
