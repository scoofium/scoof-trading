#include "robot/setup/StrategyFile.h"

#include <format>
#include <fstream>
#include <iterator>
#include <string>

#include <simdjson.h>

namespace scoof::robot {
    namespace {
        namespace json = simdjson::ondemand;

        std::unexpected<OptionError> invalid(std::string detail) {
            return std::unexpected(OptionError{OptionErrc::invalid_file, std::move(detail)});
        }

        // A number as it is written, without what follows it.
        std::string_view trimmed(std::string_view token) noexcept {
            while (!token.empty() && (token.back() == ' ' || token.back() == '\t' || token.back() == '\n' || token.back() == '\r' || token.back() == ',' || token.back() == '}')) {
                token.remove_suffix(1);
            }
            return token;
        }

        // The parameters of "params": each a string, a number or a boolean, kept as text.
        [[nodiscard]]
        std::expected<void, OptionError> read_params(json::value value, StrategyValues& params) {
            json::object object;
            if (value.get_object().get(object) != simdjson::SUCCESS) {
                return invalid("\"params\" is not an object of the strategy's parameters");
            }
            for (auto field: object) {
                std::string_view name;
                json::value given;
                if (field.unescaped_key().get(name) != simdjson::SUCCESS || field.value().get(given) != simdjson::SUCCESS) {
                    return invalid("\"params\" is not readable as JSON");
                }
                const std::string key(name); // the view does not last past the value's reading
                if (params.find(key) != nullptr) {
                    return invalid(std::format("the parameter \"{}\" is given twice", key));
                }
                json::json_type type;
                if (given.type().get(type) != simdjson::SUCCESS) {
                    return invalid(std::format("the parameter \"{}\" has no readable value", key));
                }
                switch (type) {
                    case json::json_type::string: {
                        std::string_view text;
                        if (given.get_string().get(text) != simdjson::SUCCESS) {
                            return invalid(std::format("the parameter \"{}\" is no readable string", key));
                        }
                        params.set(key, text);
                        break;
                    }
                    case json::json_type::number:
                        // As written: a decimal read as a double would not be what was meant.
                        params.set(key, trimmed(given.raw_json_token()));
                        break;
                    case json::json_type::boolean: {
                        bool flag = false;
                        if (given.get_bool().get(flag) != simdjson::SUCCESS) {
                            return invalid(std::format("the parameter \"{}\" is neither true nor false", key));
                        }
                        params.set(key, flag ? "true" : "false");
                        break;
                    }
                    default:
                        return invalid(std::format("the parameter \"{}\" is not a string, a number, true or false", key));
                }
            }
            return {};
        }
    }

    std::expected<StrategyOptions, OptionError> parse_strategy_json(const std::string_view text) {
        json::parser parser;
        const simdjson::padded_string padded(text);
        json::document document;
        json::object root;
        if (parser.iterate(padded).get(document) != simdjson::SUCCESS || document.get_object().get(root) != simdjson::SUCCESS) {
            return invalid("not a JSON object of \"strategy\" and \"params\"");
        }
        StrategyOptions options;
        bool has_params = false;
        for (auto field: root) {
            std::string_view key;
            json::value value;
            if (field.unescaped_key().get(key) != simdjson::SUCCESS || field.value().get(value) != simdjson::SUCCESS) {
                return invalid("not readable as JSON");
            }
            if (key == "strategy") {
                std::string_view name;
                if (options.strategy || value.get_string().get(name) != simdjson::SUCCESS) {
                    return invalid("\"strategy\" is not the name of one strategy");
                }
                options.strategy = std::string(name);
            } else if (key == "params") {
                if (has_params) {
                    return invalid("\"params\" is given twice");
                }
                has_params = true;
                if (const auto read = read_params(value, options.params); !read) {
                    return std::unexpected(read.error());
                }
            } else {
                return invalid(std::format("\"{}\" is neither \"strategy\" nor \"params\"", std::string(key)));
            }
        }
        if (!document.at_end()) {
            return invalid("something follows the JSON object");
        }
        return options;
    }

    std::expected<StrategyOptions, OptionError> read_strategy_file(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return std::unexpected(OptionError{OptionErrc::unreadable_file, std::format("{} cannot be read", path.string())});
        }
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        if (file.bad()) {
            return std::unexpected(OptionError{OptionErrc::unreadable_file, std::format("{} cannot be read", path.string())});
        }
        auto options = parse_strategy_json(text);
        if (!options) {
            return std::unexpected(OptionError{options.error().errc, std::format("{}: {}", path.string(), options.error().detail)});
        }
        return options;
    }
}
