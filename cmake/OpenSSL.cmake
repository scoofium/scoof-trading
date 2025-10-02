include(FetchContent)

FetchContent_Declare(
        openssl
        GIT_REPOSITORY https://github.com/openssl/openssl.git
        GIT_TAG        openssl-3.6.0
)

FetchContent_MakeAvailable(openssl)