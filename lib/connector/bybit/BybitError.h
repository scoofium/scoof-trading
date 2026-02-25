#pragma once
#include <cstddef>
#include <string_view>

namespace core::bybit {
    /*
     * Bybit REST API error code
     * https://bybit-exchange.github.io/docs/v5/error
     */
    class BybitError final {
    public:
        explicit BybitError(const std::size_t code) noexcept:
            m_code(code) {}

        [[nodiscard]]
        std::string_view what() const noexcept;

        [[nodiscard]]
        std::size_t code() const noexcept { return m_code; }

    private:
        std::size_t m_code;
    };
}
