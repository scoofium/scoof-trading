#pragma once

#include <string_view>

namespace scoof::ui {
    // Items drawn while this lives are told from others of the same label by `id`: as the rows
    // of a list, each of its item's address, whose labels may repeat.
    class IdScope final {
    public:
        explicit IdScope(const void* id);
        explicit IdScope(std::string_view id);

        IdScope(const IdScope&) = delete;
        IdScope& operator=(const IdScope&) = delete;
        ~IdScope();
    };
}
