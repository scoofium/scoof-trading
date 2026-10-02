#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <functional>
#include <string_view>
#include <tuple>
#include <unordered_map>

#include "bus/Handles.h"
#include "DataType.h"
#include "StringMap.h"
#include "str/CString.h"

namespace scoof {
    /**
     * Keeps the most recent items of each data type per key, oldest dropped first, together with
     * the bus topic they are published on, as a Topic handle so publishing needs no lookup.
     */
    template<MarketData... Ts>
    class DataCache final {
    public:
        template<typename T>
        struct Entry {
            explicit Entry(const std::string_view topic):
                topic(topic) {}

            Topic<T> topic;
            std::deque<T> history;
            std::optional<std::chrono::milliseconds> last_ts;
        };

        /// `capacity` 0 keeps no history; `validate_sequence` rejects items older than the last one per key.
        explicit DataCache(const std::size_t capacity, const bool validate_sequence) noexcept:
            _capacity(capacity),
            _validate_sequence(validate_sequence) {}

        /// Records `item` and returns its entry, or null if the sequence check rejected it.
        template<typename T> requires one_of<T, Ts...>
        const Entry<T>* add(const T& item) {
            auto& entries = std::get<Entries<T>>(_entries);
            const auto& key_holder = DataTraits<T>::key(item); // may be a temporary std::string
            const std::string_view key = key_holder;

            auto it = entries.find(key);
            if (it == entries.end()) {
                it = DataType<Ts...>::template of<T>().with_topic(key, [&](const std::string_view topic) {
                    return entries.try_emplace(CString<>(key), topic).first;
                });
            }

            Entry<T>& entry = it->second;
            const std::chrono::milliseconds ts = item.ts_event();
            if (_validate_sequence && entry.last_ts && ts < *entry.last_ts) {
                return nullptr;
            }

            entry.last_ts = ts;
            if (_capacity != 0) {
                if (entry.history.size() == _capacity) {
                    entry.history.pop_front();
                }
                entry.history.push_back(item);
            }
            return &entry;
        }

        /// Most recent item of type T for `key`, or null.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        const T* last(const std::string_view key) const {
            const auto& history = this->history<T>(key);
            return history.empty() ? nullptr : &history.back();
        }

        /// Up to `capacity` recent items of type T for `key`, oldest first.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        const std::deque<T>& history(const std::string_view key) const {
            static const std::deque<T> empty;
            const auto& entries = std::get<Entries<T>>(_entries);
            const auto it = entries.find(key);
            return it == entries.end() ? empty : it->second.history;
        }

        void clear() noexcept {
            std::apply([](auto&... entries) { (entries.clear(), ...); }, _entries);
        }

    private:
        template<typename T>
        using Entries = std::unordered_map<CString<>, Entry<T>, StringHash, std::equal_to<>>; // by key

        std::size_t _capacity;
        bool _validate_sequence;
        std::tuple<Entries<Ts>...> _entries;
    };
}
