#include "protocol/common/ParseBuffers.h"

#include "protocol/details/JsonDocument.h"

namespace scoof::protocol {
    ParseBuffers::ParseBuffers():
        _document(std::make_unique<details::JsonDocument>()) {}

    ParseBuffers::~ParseBuffers() = default;
    ParseBuffers::ParseBuffers(ParseBuffers&&) noexcept = default;
    ParseBuffers& ParseBuffers::operator=(ParseBuffers&&) noexcept = default;
}
