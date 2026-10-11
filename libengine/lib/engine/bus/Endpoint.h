#pragma once

#include <string_view>

#include "engine/bus/details/Resolution.h"
#include "tools/str/CString.h"

namespace scoof {
    template<typename... Ts>
    class MessageBus;

    // An endpoint that takes messages of type T, resolved on first use like a Topic. Sending through
    // it skips the lookup, and a message of another type does not compile.
    template<typename T>
    class Endpoint final {
    public:
        explicit Endpoint(const std::string_view name):
            _name(name) {}

        [[nodiscard]]
        std::string_view name() const noexcept {
            return _name.view();
        }

    private:
        template<typename...>
        friend class MessageBus;

        CString<> _name;
        mutable details::Resolution _resolved;
    };
}
