#pragma once

#include <expected>
#include <iosfwd>

#include "Candles.h"

namespace core::algo {
    class OhlcvCsvFileError final {
        friend class OhlcvCsvFile;
    public:
        enum class Type: std::uint8_t {
            INVALID_HEADER,
            INVALID_TIMESTAMP,
            INVALID_OHCLV,
        };

        [[nodiscard]]
        std::string_view what() const noexcept;

        [[nodiscard]]
        Type type() const noexcept { return m_type; }

    private:
        explicit OhlcvCsvFileError(const Type type) noexcept:
            m_type{type} {}

        Type m_type;
    };

    class OhlcvCsvFile final {
    public:
        static void save(const Candles& candles, std::ostream& os);
        static std::expected<Candles, OhlcvCsvFileError> load(std::istream &is);
    };
}