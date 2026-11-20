#include "connect/ilp/details/ServerReplies.h"

#include <cstdint>
#include <string>

#include <simdjson.h>

namespace scoof::ilp::detail {
    namespace {
        // The root of `body` if it is a JSON object. `padded` holds it, as simdjson reads past
        // the end of its input.
        [[nodiscard]]
        std::optional<simdjson::dom::object> parse_object(simdjson::dom::parser& parser, std::string& padded, const std::string_view body) {
            padded.assign(body);
            padded.resize(body.size() + simdjson::SIMDJSON_PADDING);
            simdjson::dom::element document;
            simdjson::dom::object root;
            if (parser.parse(padded.data(), body.size(), false).get(document) != simdjson::SUCCESS
                || document.get_object().get(root) != simdjson::SUCCESS) {
                return std::nullopt;
            }
            return root;
        }
    }

    std::optional<std::vector<int>> taken_versions(const std::string_view body) {
        simdjson::dom::parser parser;
        std::string padded;
        const auto root = parse_object(parser, padded, body);
        if (!root) {
            return std::nullopt;
        }

        simdjson::dom::array versions;
        if ((*root)["config"]["line.proto.support.versions"].get_array().get(versions) != simdjson::SUCCESS) {
            return std::vector{1};
        }
        std::vector<int> taken;
        for (const auto element: versions) {
            std::int64_t version = 0;
            if (element.get_int64().get(version) != simdjson::SUCCESS) {
                return std::nullopt;
            }
            taken.push_back(static_cast<int>(version));
        }
        return taken;
    }

    void read_error(const std::string_view body, const bool json, IlpFailure& failure) {
        failure.message = std::string(body);
        if (!json) {
            return;
        }
        simdjson::dom::parser parser;
        std::string padded;
        const auto root = parse_object(parser, padded, body);
        if (!root) {
            return;
        }

        std::string_view text;
        if ((*root)["message"].get_string().get(text) == simdjson::SUCCESS) {
            failure.message = std::string(text);
        }
        if ((*root)["code"].get_string().get(text) == simdjson::SUCCESS) {
            failure.code = std::string(text);
        }
        if ((*root)["errorId"].get_string().get(text) == simdjson::SUCCESS) {
            failure.error_id = std::string(text);
        }
        std::int64_t line = 0;
        if ((*root)["line"].get_int64().get(line) == simdjson::SUCCESS) {
            failure.line = line;
        }
    }
}
