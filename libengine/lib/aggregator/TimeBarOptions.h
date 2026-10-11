#pragma once

namespace scoof {
    struct TimeBarOptions {
        // Whether a span without updates still makes a bar, flat at the last close, as
        // NautilusTrader does by default; otherwise such spans are skipped.
        bool build_with_no_updates = true;
    };
}
