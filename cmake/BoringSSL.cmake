include(FetchContent)

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

FetchContent_Declare(
        boringssl
        URL https://github.com/google/boringssl/releases/download/0.20260813.0/boringssl-0.20260813.0.tar.gz
        URL_HASH SHA256=37e23cb9a5fa54f01b07cadd653cebc1d1b235945439a6c334fea58ea47b5b0a
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(boringssl)