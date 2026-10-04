#pragma once

#include <cstddef>
#include <functional>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>

#include "domain/InstrumentId.h"
#include "instrument/Instrument.h"
#include "str/CString.h"

namespace scoof {
    // The instruments known, by id. Not thread-safe.
    //
    // References to instruments stay valid as others are added; replacing one changes it in
    // place, so a reference to it then sees the new one.
    class Instruments final {
    public:
        // Adds `instrument`, or replaces the one of the same id, as when a venue changes its
        // limits. Returns it as stored.
        const Instrument& add(Instrument instrument) {
            const std::string_view id = spec_of(instrument).id().value();
            if (const auto it = _by_id.find(id); it != _by_id.end()) {
                it->second = std::move(instrument);
                return it->second;
            }
            // The id fits, as an InstrumentId's value does.
            return _by_id.emplace(Key::from_unchecked(id), std::move(instrument)).first->second;
        }

        // The instrument with the whole id `id`, "<symbol>.<venue>"; null if there is none.
        [[nodiscard]]
        const Instrument* find(const std::string_view id) const noexcept {
            const auto it = _by_id.find(id);
            return it == _by_id.end() ? nullptr : &it->second;
        }

        [[nodiscard]]
        const Instrument* find(const InstrumentId& id) const noexcept {
            return find(id.value());
        }

        // The instrument with id `id` if it is a T; null if there is none, or it is another kind.
        template<typename T>
        [[nodiscard]]
        const T* find_as(const std::string_view id) const noexcept {
            const Instrument* instrument = find(id);
            return instrument == nullptr ? nullptr : std::get_if<T>(instrument);
        }

        template<typename T>
        [[nodiscard]]
        const T* find_as(const InstrumentId& id) const noexcept {
            return find_as<T>(id.value());
        }

        // Every instrument, in no particular order.
        [[nodiscard]]
        auto all() const noexcept {
            return std::views::values(_by_id);
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _by_id.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _by_id.empty();
        }

    private:
        // Inline, and hashed and compared by value with any std::string_view: a lookup by
        // view builds no key and allocates nothing.
        using Key = CString<InstrumentId::MAX_LEN>;

        std::unordered_map<Key, Instrument, std::hash<Key>, std::equal_to<>> _by_id;
    };
}
