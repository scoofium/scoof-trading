#include "adapter/common/protocol/ParseBuffers.h"

#include "adapter/common/protocol/details/JsonDocument.h"

namespace scoof::protocol {
    ParseBuffers::ParseBuffers():
        _document(std::make_unique<details::JsonDocument>()) {}

    ParseBuffers::~ParseBuffers() = default;
    ParseBuffers::ParseBuffers(ParseBuffers&&) noexcept = default;
    ParseBuffers& ParseBuffers::operator=(ParseBuffers&&) noexcept = default;
}
