#pragma once

#include <chrono>
#include <ctime>
#include <vector>
#include <iosfwd>

namespace core::algo {
    class Candles final {
    public:
        void reverse(std::size_t size);

        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_timestamps.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return m_timestamps.empty();
        }

        [[nodiscard]]
        std::span<double const> close() const noexcept {
            return m_close_prices;
        }

        [[nodiscard]]
        std::span<double const> open() const noexcept {
            return m_open_prices;
        }

        [[nodiscard]]
        std::span<double const> high() const noexcept {
            return m_high_prices;
        }

        [[nodiscard]]
        std::span<double const> low() const noexcept {
            return m_low_prices;
        }

        [[nodiscard]]
        std::chrono::milliseconds timestamp(const std::size_t idx) const noexcept {
            return m_timestamps[idx];
        }

        void add_candle(std::chrono::milliseconds timestamp, double open_price, double high_price, double low_price, double close_price, double volume);

        void to_csv(std::ostream& os) const;

    private:
        std::vector<std::chrono::milliseconds> m_timestamps;
        std::vector<double> m_open_prices;
        std::vector<double> m_high_prices;
        std::vector<double> m_low_prices;
        std::vector<double> m_close_prices;
        std::vector<double> m_volume;
    };
}