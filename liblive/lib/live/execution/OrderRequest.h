#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::live {
    // The requests a venue's execution client makes of an order.
    enum class OrderRequest: std::uint8_t {
        submit,
        modify,
        cancel,
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const OrderRequest request) noexcept {
        switch (request) {
            case OrderRequest::submit:
                return "submit";
            case OrderRequest::modify:
                return "modify";
            case OrderRequest::cancel:
                return "cancel";
        }
        return "request";
    }
}
