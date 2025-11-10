#include "LogSettings.h"

#include <utility>

static constexpr std::string_view LEVEL = "level";
static constexpr std::string_view FILE_LOG = "file";

std::string_view LogParseError::what() const noexcept {
    switch (m_type) {
        case Type::EMPTY:          return "is not specified";
        case Type::INVALID_FORMAT: return "invalid format";
        case Type::UNKNOWN_KEY:    return "unknown key";
        default: std::unreachable();
    }
}

std::expected<LogSettings, LogParseError> LogSettings::parse_pairs(const std::string_view buffer) {
    std::unordered_map<std::string_view, logpair::Pair> pairs;
    std::size_t loc{};
    while (true) {
        const auto eq = buffer.find('=', loc);
        if (eq == std::string_view::npos) {
            return LogParseError::invalid_format();
        }

        const auto key = buffer.substr(loc, eq-loc);
        const auto comma = buffer.find(',', eq + 1);
        if (comma == std::string_view::npos) {
            const auto value = buffer.substr(eq + 1);
            auto pair = make_pair(key, value);
            if (!pair.has_value()) return std::unexpected(pair.error());

            pairs.emplace(std::move(pair.value()));
            return LogSettings(std::move(pairs));
        }

        const auto value = buffer.substr(eq + 1, comma-(eq+1));
        auto pair = make_pair(key, value);
        if (!pair.has_value()) return std::unexpected(pair.error());

        pairs.emplace(std::move(pair.value()));
        loc = comma + 1;
    }
}

logpair::LogLevel LogSettings::level() const noexcept {
    const auto level = m_pair.find(LEVEL);
    if (level == std::end(m_pair)) {
        return logpair::LogLevel(0UL);
    }

    return std::get<logpair::LogLevel>(level->second);
}

const logpair::LogFile& LogSettings::file() const noexcept {
    const auto file = m_pair.find(FILE_LOG);
    if (file == std::end(m_pair)) {
        static constexpr logpair::LogFile file_("robot.log");
        return file_;
    }

    return std::get<logpair::LogFile>(file->second);
}


std::expected<std::pair<std::string_view, logpair::Pair>, LogParseError> LogSettings::make_pair(const std::string_view key, const std::string_view value) {
    if (value.empty()) {
        return LogParseError::invalid_format();
    }

    if (key == "level") {
        char* end_ptr{};
        const auto level = std::strtol(value.data(), &end_ptr, 10);
        if (end_ptr != value.end()) {
            return LogParseError::invalid_format();
        }

        return std::make_pair(LEVEL, logpair::LogLevel(level));
    }
    if (key == "file") {
        return std::make_pair(FILE_LOG, logpair::LogFile(std::string(value)));
    }

    return LogParseError::unknown_key();
}
