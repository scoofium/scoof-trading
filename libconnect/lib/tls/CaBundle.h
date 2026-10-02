#pragma once

#include <string_view>

namespace scoof::tls {
    // Mozilla's CA certificates in PEM, compiled in (see cmake/CaBundle.cmake); empty when
    // built with SCOOF_EMBED_CA_BUNDLE off.
    std::string_view ca_bundle();
}
