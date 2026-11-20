#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace scoof::collector {
    // How fresh one kind of an instrument's recorded data is at one time: when its last item
    // was received, and how long ago that is, from the start of the recording when none has
    // been. `stale` says whether that is longer than it should be, of the kinds that should
    // never go quiet that long; none of those that may, as a quiet market's trades, or funding
    // rates, which venues give only when they change.
    struct DataFreshness final {
        std::chrono::milliseconds ts{};
        std::string instrument;
        std::string_view data; // as the files name it: "trades", "quotes", "orderbook", "funding"
        std::uint64_t items = 0;
        std::optional<std::chrono::milliseconds> last{};
        std::chrono::milliseconds age{};
        std::optional<bool> stale{};

        // Appends each field's name and value, as a hash has them: times in milliseconds since
        // the epoch, `age_ms` in milliseconds, `stale` as "1" or "0", and "" for what is none,
        // so that a hash written over keeps nothing of what it held before.
        void add_fields(std::vector<std::string>& fields) const {
            const auto add = [&fields](const char* name, std::string value) {
                fields.emplace_back(name);
                fields.push_back(std::move(value));
            };
            add("ts", std::to_string(ts.count()));
            add("instrument", instrument);
            add("data", std::string(data));
            add("items", std::to_string(items));
            add("last", last ? std::to_string(last->count()) : std::string());
            add("age_ms", std::to_string(age.count()));
            add("stale", stale ? std::string(*stale ? "1" : "0") : std::string());
        }
    };
}
