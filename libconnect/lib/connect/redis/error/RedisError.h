#pragma once

#include <cstdint>
#include <system_error>
#include <type_traits>

namespace scoof::redis {
    // Why a request got no replies, why a reply holds no value of the type asked for, or why a
    // client could not be created. Compare against these instead of the Boost.Redis or Asio
    // error in RedisFailure::cause.
    enum class errc: std::uint8_t {
        // A request.
        timeout = 1,     // no replies within RedisOptions::request_timeout, connected or not
        connection_lost, // the connection broke after the request was sent, before its replies
        aborted,         // close() was called before the replies arrived
        protocol_error,  // the replies could not be read

        // A reply, as RedisReply's accessors find it.
        server_error,    // the server answered with an error, whose text is the failure's detail
        null_reply,      // the server answered with null, e.g. GET of a key that does not exist
        unexpected_type, // the reply is of a type that does not hold what was asked for
        not_a_number,    // a string that was asked for as a number holds none

        // TLS could not be set up, so the client was not created.
        tls_setup_failed,        // the TLS context could not be created or configured
        ca_file_not_found,       // SSL_CERT_FILE names a file that does not exist
        ca_dir_not_found,        // SSL_CERT_DIR names a directory that does not exist
        ca_file_invalid,         // the CA file could not be loaded, e.g. it holds no certificates
        no_ca_certificates,      // no CA file or directory exists, and no CA bundle was built in
        ca_certificates_invalid, // RedisOptions::ca_certificates holds no usable certificate
    };

    const std::error_category& redis_category() noexcept;

    inline std::error_code make_error_code(const errc e) noexcept {
        return {static_cast<int>(e), redis_category()};
    }
}

template<>
struct std::is_error_code_enum<scoof::redis::errc>: std::true_type {};
