#pragma once

#include <concepts>
#include <cstddef>
#include <format>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace scoof::redis {
    // Commands to send together, as a pipeline: they go out in one write and their replies come
    // back in order, one each, as RedisReplies.
    //
    // An argument is sent as its text: strings as they are, anything else as std::format("{}")
    // writes it, so numbers in their shortest form that reads back the same.
    //
    // SUBSCRIBE and its kin do not belong here: RedisClient::subscribe() and the others send
    // them, and send them again after a reconnect.
    class RedisRequest final {
    public:
        RedisRequest() = default;

        // A request of one command.
        template<typename... Args>
        explicit RedisRequest(const std::string_view command, const Args&... args) {
            push(command, args...);
        }

        // Adds a command, e.g. push("SET", key, price, "PX", 5000).
        template<typename... Args>
        RedisRequest& push(const std::string_view command, const Args&... args) {
            _args.emplace_back(command);
            (_args.push_back(to_argument(args)), ...);
            _ends.push_back(_args.size());
            return *this;
        }

        // Adds a command whose arguments are those of a range, e.g. push_range("MGET", keys).
        template<std::ranges::input_range Range>
        RedisRequest& push_range(const std::string_view command, const Range& range) {
            _args.emplace_back(command);
            append(range);
            return *this;
        }

        // Adds a command whose arguments are `key`, then those of a range, e.g.
        // push_range("SADD", "symbols", names).
        template<std::ranges::input_range Range>
        RedisRequest& push_range(const std::string_view command, const std::string_view key, const Range& range) {
            _args.emplace_back(command);
            _args.emplace_back(key);
            append(range);
            return *this;
        }

        // The number of commands, and of the replies to expect.
        [[nodiscard]]
        std::size_t commands() const noexcept {
            return _ends.size();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _ends.empty();
        }

        // The command at `index`, its name first.
        [[nodiscard]]
        std::span<const std::string> command(const std::size_t index) const noexcept {
            const std::size_t begin = index == 0 ? 0 : _ends[index - 1];
            return std::span(_args).subspan(begin, _ends[index] - begin);
        }

    private:
        template<typename Range>
        void append(const Range& range) {
            for (const auto& arg: range) {
                _args.push_back(to_argument(arg));
            }
            _ends.push_back(_args.size());
        }

        template<typename T>
        [[nodiscard]]
        static std::string to_argument(const T& value) {
            if constexpr (std::convertible_to<const T&, std::string_view>) {
                return std::string(std::string_view(value));
            } else {
                return std::format("{}", value);
            }
        }

        std::vector<std::string> _args; // every command's, the name first
        std::vector<std::size_t> _ends; // where each command's arguments end in _args
    };
}
