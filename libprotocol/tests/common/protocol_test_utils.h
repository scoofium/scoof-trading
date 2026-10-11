#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

#include <gtest/gtest.h>

#include "protocol/common/DecimalText.h"
#include "protocol/common/ParseError.h"

namespace scoof::protocol::test {
    inline void expect_decimal(const Decimal value, const std::int64_t raw, const unsigned precision) {
        EXPECT_EQ(value.raw(), raw);
        EXPECT_EQ(value.precision(), precision);
    }

    inline void expect_decimal(const std::optional<Decimal>& value, const std::int64_t raw, const unsigned precision) {
        ASSERT_TRUE(value.has_value());
        expect_decimal(*value, raw, precision);
    }

    // `text` parsed by a WebSocket parser as a T, failing the test if it is not.
    template<typename T, typename Parser>
    T parse_as(Parser& parser, const std::string_view text) {
        auto result = parser.parse(text);
        if (!result) {
            ADD_FAILURE() << to_string(result.error().errc) << " at '" << result.error().field << "'";
            return T{};
        }
        if (!std::holds_alternative<T>(*result)) {
            ADD_FAILURE() << "another message type, index " << result->index();
            return T{};
        }
        return std::get<T>(std::move(*result));
    }

    // Why a WebSocket parser rejects `text`, failing the test if it does not.
    template<typename Parser>
    ParseError parse_error(Parser& parser, const std::string_view text) {
        const auto result = parser.parse(text);
        EXPECT_FALSE(result) << "parsed";
        return result ? ParseError{} : result.error();
    }
}
