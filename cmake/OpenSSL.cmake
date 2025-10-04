include(FetchContent)

FetchContent_Declare(
        openssl
        GIT_REPOSITORY https://github.com/openssl/openssl.git
        GIT_TAG        openssl-3.6.0
        GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(openssl)