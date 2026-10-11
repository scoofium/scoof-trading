#include "adapter/common/stream/Backoff.h"

#include <algorithm>

namespace scoof::adapter {
    namespace {
        // Options that make sense whatever was asked for: a delay of at least 1 ms, a maximum
        // no smaller than it, and a jitter between none and all.
        BackoffOptions sanitized(BackoffOptions options) noexcept {
            options.initial = std::max(options.initial, std::chrono::milliseconds(1));
            options.max = std::max(options.max, options.initial);
            options.jitter = std::clamp(options.jitter, 0.0, 1.0);
            return options;
        }
    }

    Backoff::Backoff(const BackoffOptions options, const std::uint64_t seed):
        _options(sanitized(options)),
        _base(_options.initial),
        _random(seed) {}

    std::chrono::milliseconds Backoff::next() {
        const auto base = _base;
        // Doubled up to the maximum, without doubling past it: a maximum near the range's
        // end would overflow.
        _base = _base > _options.max / 2 ? _options.max : _base * 2;
        ++_attempts;

        if (_options.jitter == 0.0) {
            return base;
        }
        // Up to `jitter` of the delay off, so the delay is between (1 - jitter) and 1 times base.
        std::uniform_real_distribution<double> off(0.0, _options.jitter);
        const auto cut = std::chrono::milliseconds(static_cast<std::int64_t>(static_cast<double>(base.count()) * off(_random)));
        return std::max(base - cut, std::chrono::milliseconds(1));
    }

    void Backoff::reset() noexcept {
        _base = _options.initial;
        _attempts = 0;
    }
}
