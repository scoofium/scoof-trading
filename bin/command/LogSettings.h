#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <variant>
#include <unordered_map>

namespace logpair {
    struct LogFile final {
        std::string name;
    };

    struct LogLevel final {
        std::size_t level;
    };

    using Pair = std::variant<LogLevel, LogFile>;

    inline auto operator<=>(const Pair& lhs, const Pair& rhs) noexcept {
        return lhs.index() <=> rhs.index();
    }
}

class LogParseError final {
    friend class LogSettings;
public:
    enum class Type: std::uint8_t {
        EMPTY,
        INVALID_FORMAT,
        UNKNOWN_KEY,
    };

    [[nodiscard]]
    std::string_view what() const noexcept;

    [[nodiscard]]
    Type type() const noexcept { return m_type; }

private:
    explicit constexpr LogParseError(const Type ty) noexcept:
        m_type(ty) {}

    static consteval std::unexpected<LogParseError> empty() {
        return std::unexpected(LogParseError(Type::EMPTY));
    }

    static consteval std::unexpected<LogParseError> unknown_key() {
        return std::unexpected(LogParseError(Type::UNKNOWN_KEY));
    }

    static consteval std::unexpected<LogParseError> invalid_format() {
        return std::unexpected(LogParseError(Type::INVALID_FORMAT));
    }

    Type m_type;
};

class LogSettings final {
public:
    [[nodiscard]]
    static std::expected<LogSettings, LogParseError> parse_pairs(std::string_view buffer);

    [[nodiscard]]
    logpair::LogLevel level() const noexcept;

    [[nodiscard]]
    const logpair::LogFile& file() const noexcept;

private:
    explicit LogSettings(std::unordered_map<std::string_view, logpair::Pair>&& pair) noexcept:
        m_pair(std::move(pair)) {}

    [[nodiscard]]
    static std::expected<std::pair<std::string_view, logpair::Pair>, LogParseError> make_pair(std::string_view key, std::string_view value);

    std::unordered_map<std::string_view, logpair::Pair> m_pair;
};