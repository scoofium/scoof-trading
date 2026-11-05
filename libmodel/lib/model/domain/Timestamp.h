#pragma once

#include <chrono>
#include <compare>
#include <format>
#include <iosfwd>
#include <optional>
#include <type_traits>

namespace scoof {
    struct VenueTag;
    struct LocalTag;

    // A time, in milliseconds since the epoch, by one clock: `Clock` is a tag saying whose. Times
    // of a clock compare and subtract, and move by durations; those of different clocks do
    // neither, as their difference holds any skew between the clocks, and neither becomes the
    // other. Going from one to another goes through since_epoch(), so that it shows.
    //
    // Plain durations become either, as what a venue's message or a file gives has no clock of
    // its own until it is put where it belongs. It never turns back without since_epoch().
    template<typename Clock>
    class Timestamp final {
    public:
        constexpr Timestamp() noexcept = default;

        template<typename Rep, typename Period>
            requires std::is_convertible_v<std::chrono::duration<Rep, Period>, std::chrono::milliseconds>
        constexpr Timestamp(const std::chrono::duration<Rep, Period> since_epoch) noexcept: // NOLINT(google-explicit-constructor)
            _since_epoch(since_epoch) {}

        [[nodiscard]]
        constexpr std::chrono::milliseconds since_epoch() const noexcept {
            return _since_epoch;
        }

        friend constexpr auto operator<=>(Timestamp, Timestamp) noexcept = default;

        // Templates, so that a duration moves a time rather than becoming a time to subtract.
        template<typename Rep, typename Period>
            requires std::is_convertible_v<std::chrono::duration<Rep, Period>, std::chrono::milliseconds>
        friend constexpr Timestamp operator+(const Timestamp time, const std::chrono::duration<Rep, Period> by) noexcept {
            return Timestamp(time._since_epoch + std::chrono::milliseconds(by));
        }

        template<typename Rep, typename Period>
            requires std::is_convertible_v<std::chrono::duration<Rep, Period>, std::chrono::milliseconds>
        friend constexpr Timestamp operator-(const Timestamp time, const std::chrono::duration<Rep, Period> by) noexcept {
            return Timestamp(time._since_epoch - std::chrono::milliseconds(by));
        }

        friend constexpr std::chrono::milliseconds operator-(const Timestamp a, const Timestamp b) noexcept {
            return a._since_epoch - b._since_epoch;
        }

        // What a test says of one that fails. A template, so that only its users need <ostream>.
        template<typename Char, typename Traits>
        friend std::basic_ostream<Char, Traits>& operator<<(std::basic_ostream<Char, Traits>& out, const Timestamp time) {
            return out << time._since_epoch.count() << "ms";
        }

    private:
        std::chrono::milliseconds _since_epoch{};
    };

    // When something happened by the venue's clock: only ever a time the venue gave.
    using VenueTime = Timestamp<VenueTag>;

    // When something was made here, by this process's clock.
    using LocalTime = Timestamp<LocalTag>;

    template<typename T>
    struct IsTimestamp: std::false_type {};

    template<typename Clock>
    struct IsTimestamp<Timestamp<Clock>>: std::true_type {};

    // A time by either clock: what a format writes the same way.
    template<typename T>
    concept AnyTimestamp = IsTimestamp<T>::value;

    // The venue's time if it gave one, else ours: for saying when something last happened, not
    // for working anything out, as what it comes to may be of either clock.
    [[nodiscard]]
    constexpr std::chrono::milliseconds venue_or_local(const std::optional<VenueTime> venue, const LocalTime local) noexcept {
        return venue ? venue->since_epoch() : local.since_epoch();
    }
}

template<typename Clock, typename Char>
struct std::formatter<scoof::Timestamp<Clock>, Char>: std::formatter<std::chrono::milliseconds, Char> {
    template<typename Context>
    auto format(const scoof::Timestamp<Clock> time, Context& context) const {
        return std::formatter<std::chrono::milliseconds, Char>::format(time.since_epoch(), context);
    }
};
