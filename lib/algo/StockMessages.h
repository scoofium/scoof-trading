#pragma once
#include <cstddef>
#include <boost/json.hpp>

#include "algo/Instrument.h"

namespace core::algo {
    enum class OrderType: std::uint8_t {
        BUY,
        SELL,
    };

    inline std::string_view to_string(const OrderType type) noexcept {
        switch (type) {
            case OrderType::BUY:  return "buy";
            case OrderType::SELL: return "sell";
            default: std::unreachable();
        }
    }

    inline OrderType to_order_type(const std::string_view name) noexcept {
        if (name == "buy") return OrderType::BUY;
        if (name == "sell") return OrderType::SELL;
        std::unreachable();
    }

    class SystemTime final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const SystemTime& t);

        const std::size_t ts;
    };

    class Balance final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const Balance& t);

        std::double_t balance{};
        std::double_t frozen_balance{};
        std::double_t available_balance{};
    };

    class AccountBalance final {
    public:
        friend std::ostream &operator<<(std::ostream &os, const AccountBalance &t);

        const std::double_t eqUsd;
        const std::double_t frozen_balance;
        const std::double_t available_balance;
    };

    class Order final {
    public:
        friend std::ostream& operator<<(std::ostream& os, const Order& t);

        std::double_t trade_amount() const noexcept {
            return std::floor(amount*price);
        }

        const std::double_t amount;
        const std::double_t price;
        const std::size_t ordId;
        const Instrument instrument;
        const OrderType order_type;
    };

    enum class OrderState: std::uint8_t {
        Canceled,
        Live,
        Partially_filled,
        Filled,
        Mmp_canceled,
    };

    inline std::string_view to_string(const OrderState state) noexcept {
        switch (state) {
            case OrderState::Canceled:         return "canceled";
            case OrderState::Live:             return "live";
            case OrderState::Partially_filled: return "partially_filled";
            case OrderState::Filled:           return "filled";
            case OrderState::Mmp_canceled:     return "mmp_canceled";
            default: std::unreachable();
        }
    }

    inline OrderState to_order_state(const std::string_view name) noexcept {
        if (name == "canceled") return OrderState::Canceled;
        if (name == "live") return OrderState::Live;
        if (name == "partially_filled") return OrderState::Partially_filled;
        if (name == "filled") return OrderState::Filled;
        if (name == "mmp_canceled") return OrderState::Mmp_canceled;
        std::unreachable();
    }

    std::ostream& operator<<(std::ostream& os, const OrderState& t);

    enum class TradingMode: std::uint8_t {
        PROD,
        DEMO,
    };

    class Ticker final {
    public:
        friend std::ostream &operator<<(std::ostream &os, const Ticker &t);

        const std::double_t askPrice;
        const std::double_t askAmount;

        const std::double_t bidPrice;
        const std::double_t bidAmount;

        std::time_t ts;
        Instrument instId;
    };

    enum class TimeResolution: std::uint8_t {
        SEC,
        MIN,
        HOUR,
        DAY,
    };

    inline char to_char(const TimeResolution resolution) noexcept {
        switch (resolution) {
            case TimeResolution::SEC:  return 's';
            case TimeResolution::MIN:  return 'm';
            case TimeResolution::HOUR: return 'h';
            case TimeResolution::DAY:  return 'd';
            default: std::unreachable();
        }
    }

    class TimeBar final {
    public:
        explicit constexpr TimeBar(const std::size_t count, const TimeResolution resolution) noexcept:
            m_count(count),
            m_resolution(resolution) {}

        [[nodiscard]]
        std::chrono::milliseconds time() const noexcept {
            return time_ticks(m_count);
        }

        [[nodiscard]]
        std::chrono::milliseconds time_ticks(const std::size_t count) const noexcept {
            switch (m_resolution) {
                case TimeResolution::SEC:  return std::chrono::seconds(count);
                case TimeResolution::MIN:  return std::chrono::minutes(count);
                case TimeResolution::HOUR: return std::chrono::hours(count);
                case TimeResolution::DAY:  return std::chrono::days(count);
                default: std::unreachable();
            }
        }

        [[nodiscard]]
        std::chrono::milliseconds duration_cast(const std::chrono::milliseconds duration) const noexcept {
            switch (m_resolution) {
                case TimeResolution::SEC:  return std::chrono::duration_cast<std::chrono::seconds>(duration);
                case TimeResolution::MIN:  return std::chrono::duration_cast<std::chrono::minutes>(duration);
                case TimeResolution::HOUR: return std::chrono::duration_cast<std::chrono::hours>(duration);
                case TimeResolution::DAY:  return std::chrono::duration_cast<std::chrono::days>(duration);
                default: std::unreachable();
            }
        }

        [[nodiscard]]
        TimeResolution resolution() const noexcept {
            return m_resolution;
        }

        [[nodiscard]]
        std::size_t count() const noexcept {
            return m_count;
        }


    private:
        std::size_t m_count;
        TimeResolution m_resolution;
    };
}