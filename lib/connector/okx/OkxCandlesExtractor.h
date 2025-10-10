#pragma once

#include <boost/json.hpp>
#include "algo/Candles.h"

namespace core::okx {
    class OkxCandlesExtractor final {
    public:
        void extract(std::string_view message);

        algo::Candles final() noexcept;

        [[nodiscard]]
        std::optional<std::chrono::milliseconds> latest_timestamp() const noexcept {
            if (m_candles.empty()) {
                return std::nullopt;
            }

            return m_candles.timestamp(m_candles.size()-1);
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_candles.size();
        }

    private:
        void extract_from_array(const boost::json::value& array);

        algo::Candles m_candles;
    };
}