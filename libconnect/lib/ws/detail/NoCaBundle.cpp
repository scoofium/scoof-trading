// Used instead of the generated CaBundle.cpp when SCOOF_EMBED_CA_BUNDLE is off.
#include "CaBundle.h"

namespace scoof::ws::detail {
    std::string_view ca_bundle() {
        return {};
    }
}
