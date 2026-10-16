# OpenSSL is BoringSSL here (cmake/BoringSSL.cmake), whose libraries are also named
# OpenSSL::SSL and OpenSSL::Crypto. This module is found by find_package(OpenSSL) before CMake's
# own, so that a dependency asking for OpenSSL, as Boost.Redis does, links BoringSSL rather than
# the system's OpenSSL: the two in one program clash, as they share their symbols' names.
#
# Only found, not made, here: Boost is configured before BoringSSL, and the targets a library
# links are looked up once everything is configured, by when BoringSSL.cmake has made them.
set(OpenSSL_FOUND TRUE)
set(OPENSSL_FOUND TRUE)
