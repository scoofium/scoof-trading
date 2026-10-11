// Used instead of the generated CaBundle.cpp when SCOOF_EMBED_CA_BUNDLE is off.
#include "connect/tls/CaBundle.h"

namespace scoof::tls {
    std::string_view ca_bundle() {
        return {};
    }
}
