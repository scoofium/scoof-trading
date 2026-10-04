#pragma once

#include <memory>

namespace scoof::protocol {
    namespace json {
        class JsonDocument;
    }

    // What a parser keeps between messages: simdjson's parser, and the padded copy of the input
    // it reads. Both keep their memory, so that a parser reused for each message seldom
    // allocates. Held behind a pointer, which keeps simdjson out of the parsers' public headers.
    class ParseBuffers final {
    public:
        ParseBuffers();
        ~ParseBuffers();

        ParseBuffers(ParseBuffers&&) noexcept;
        ParseBuffers& operator=(ParseBuffers&&) noexcept;

        ParseBuffers(const ParseBuffers&) = delete;
        ParseBuffers& operator=(const ParseBuffers&) = delete;

        // For the parsers' .cpp files, which include common/json/JsonDocument.h.
        [[nodiscard]]
        json::JsonDocument& document() noexcept {
            return *_document;
        }

    private:
        std::unique_ptr<json::JsonDocument> _document;
    };
}
