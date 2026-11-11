include(FetchContent)

FetchContent_Declare(
        boringssl
        URL https://github.com/google/boringssl/releases/download/0.20261105.0/boringssl-0.20261105.0.tar.gz
        URL_HASH SHA256=2df2b287f3406a3d2f7f51dccb82cffbddf6cf981811e8edcfffe8fbf02c3ac4
        SYSTEM
        EXCLUDE_FROM_ALL
)

# On x86 Windows, BoringSSL's assembly is NASM's. Without NASM installed, it is built of its
# portable C instead, slower at its ciphers and hashes but otherwise the same; CI installs NASM.
if (WIN32 AND NOT DEFINED OPENSSL_NO_ASM)
    find_program(SCOOF_NASM NAMES nasm)
    if (NOT SCOOF_NASM)
        message(STATUS "NASM not found: building BoringSSL without its assembly")
        set(OPENSSL_NO_ASM ON)
    endif ()
endif ()

# With BUILD_TESTING on (include(CTest) turns it on), BoringSSL adds its bundled GoogleTest and
# Google Benchmark, whose "benchmark" targets clash with ours from cmake/GoogleBench.cmake.
# Its tests are never built here, so configure it without them.
set(SAVED_BUILD_TESTING ${BUILD_TESTING})
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(boringssl)
set(BUILD_TESTING ${SAVED_BUILD_TESTING})

# The names FindOpenSSL.cmake says OpenSSL is found under, for the dependencies that ask for it.
add_library(OpenSSL::SSL ALIAS ssl)
add_library(OpenSSL::Crypto ALIAS crypto)
# BoringSSL is built with MSVC's _HAS_EXCEPTIONS=0, which lays out std::exception's vtable other
# than in code built with exceptions. Of no consequence, since BoringSSL throws nothing, but
# MSVC's link-time code generation compares the two and warns (C4743), which our objects' -WX
# makes fatal. Without it on BoringSSL's objects, the linker has nothing to compare them with.
# Turned off for each build type cmake/Lto.cmake turns it on for, which those settings outrank.
if (MSVC)
    set_target_properties(crypto ssl PROPERTIES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF
            INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF)
endif ()
