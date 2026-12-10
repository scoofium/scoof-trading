#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace scoof::robot {
    // The values given for a strategy's own options, by name, as text: each strategy reads its
    // own, so that what takes them, a command line or a test, needs to know none. A value, of
    // whichever thread holds it.
    class StrategyValues final {
    public:
        // The last value set for a name is the one kept.
        void set(const std::string_view name, const std::string_view value) {
            _values.insert_or_assign(std::string(name), std::string(value));
        }

        // Null for a name not given.
        [[nodiscard]]
        const std::string* find(const std::string_view name) const {
            const auto it = _values.find(name);
            return it == _values.end() ? nullptr : &it->second;
        }

        // Every value given, by name.
        [[nodiscard]]
        const std::map<std::string, std::string, std::less<>>& given() const noexcept {
            return _values;
        }

        friend bool operator==(const StrategyValues&, const StrategyValues&) = default;

    private:
        std::map<std::string, std::string, std::less<>> _values;
    };
}
