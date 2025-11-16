#pragma once

#include <chrono>
#include <vector>

#include "utils/Error.h"

namespace core::algo {
    class Candles final {
    public:
        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_timestamps.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return m_timestamps.empty();
        }

        [[nodiscard]]
        std::span<std::chrono::seconds const> timestamps() const noexcept {
            return m_timestamps;
        }

        [[nodiscard]]
        std::chrono::seconds timestamp(const std::size_t idx) const noexcept {
            assertion(idx < m_timestamps.size(), "invariant");
            return m_timestamps[idx];
        }

        [[nodiscard]]
        std::span<double const> close() const noexcept {
            return m_close_prices;
        }

        [[nodiscard]]
        double close(const std::size_t idx) const noexcept {
            assertion(idx < m_close_prices.size(), "invariant");
            return m_close_prices[idx];
        }

        [[nodiscard]]
        std::span<double const> open() const noexcept {
            return m_open_prices;
        }

        [[nodiscard]]
        double open(const std::size_t idx) const noexcept {
            assertion(idx < m_open_prices.size(), "invariant");
            return m_open_prices[idx];
        }

        [[nodiscard]]
        std::span<double const> high() const noexcept {
            return m_high_prices;
        }

        [[nodiscard]]
        double high(const std::size_t idx) const noexcept {
            assertion(idx < m_high_prices.size(), "invariant");
            return m_high_prices[idx];
        }

        [[nodiscard]]
        std::span<double const> low() const noexcept {
            return m_low_prices;
        }

        [[nodiscard]]
        double low(const std::size_t idx) const noexcept {
            assertion(idx < m_low_prices.size(), "invariant");
            return m_low_prices[idx];
        }

        [[nodiscard]]
        std::span<double const> volume() const noexcept {
            return m_volume;
        }

        [[nodiscard]]
        double volume(const std::size_t idx) const noexcept {
            return m_volume[idx];
        }

        void reverse(std::size_t size);

        void add_candle(std::chrono::seconds timestamp, double open_price, double high_price, double low_price, double close_price, double volume);

    private:
        std::vector<std::chrono::seconds> m_timestamps;
        std::vector<double> m_open_prices;
        std::vector<double> m_high_prices;
        std::vector<double> m_low_prices;
        std::vector<double> m_close_prices;
        std::vector<double> m_volume;
    };
}
