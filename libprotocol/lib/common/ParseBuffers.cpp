#include "ParseBuffers.h"

#include "common/json/JsonDocument.h"

namespace scoof::protocol {
    ParseBuffers::ParseBuffers():
        _document(std::make_unique<json::JsonDocument>()) {}

    ParseBuffers::~ParseBuffers() = default;
    ParseBuffers::ParseBuffers(ParseBuffers&&) noexcept = default;
    ParseBuffers& ParseBuffers::operator=(ParseBuffers&&) noexcept = default;
}
