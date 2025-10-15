#pragma once
#include <cstddef>
#include <string_view>

namespace core::okx {
    /*
     * Okx REST API error code
     * https://my.okx.com/docs-v5/en/#error-code-rest-api
     */
    class OkxError final {
    public:
        explicit OkxError(const std::size_t code) noexcept:
            m_code(code) {}

        [[nodiscard]]
        std::string_view what() const noexcept;

    private:
        std::size_t m_code;
    };
}