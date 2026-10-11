#pragma once

#include <system_error>

#include "connect/tls/TlsSetupFailure.h"

// Why TLS could not be set up. Each client maps TlsSetupFailure to its own error codes, so this
// is not part of either public API.
namespace scoof::tls {
    struct TlsSetupError final {
        TlsSetupFailure failure;
        std::error_code cause; // the underlying BoringSSL or file system error
    };
}
