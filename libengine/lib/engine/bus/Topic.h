#pragma once

#include <string_view>

#include "engine/bus/details/Resolution.h"
#include "tools/str/CString.h"

namespace scoof {
    template<typename... Ts>
    class MessageBus;

    // A topic that carries messages of type T, resolved by the bus on first use and then kept:
    // publishing through it skips hashing the name and looking it up. It re-resolves by itself when
    // the bus's subscriptions change in a way that moves its cache entry, or when it is used with
    // another bus, so it may be kept for as long as is convenient. A handle is used by one thread at
    // a time, like the bus.
    template<typename T>
    class Topic final {
    public:
        explicit Topic(const std::string_view name):
            _name(name) {}

        [[nodiscard]]
        std::string_view name() const noexcept {
            return _name.view();
        }

    private:
        template<typename...>
        friend class MessageBus;

        CString<> _name;
        mutable details::Resolution _resolved; // updated by a bus, through a const handle too
    };
}
