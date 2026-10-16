#pragma once

#include <expected>
#include <string>
#include <system_error>

#include <boost/asio/ssl/context.hpp>

#include "connect/redis/RedisOptions.h"

namespace scoof::redis::detail {
    // The TLS context the client's connection is made with. Boost.Redis takes a context of its
    // own, so it is not shared through TlsCache, and makes its streams itself, so what the other
    // clients set on each stream is set on the context here: the certificate is checked to be
    // issued for `host`, and `host` is sent with SNI, which some hosted Redis services need to
    // route the connection, unless it is an IP address.
    //
    // Without TLS, an unused context, as Boost.Redis needs one anyway: cheap, with no CA store
    // loaded. An errc::tls_setup_failed or CA error when TLS cannot be set up.
    [[nodiscard]]
    std::expected<boost::asio::ssl::context, std::error_code> make_redis_tls(const std::string& host, const RedisOptions& options);
}
