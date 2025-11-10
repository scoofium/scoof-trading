#pragma once

#include <string>

namespace core::algo {
    class CauseMessage {
    public:
        virtual ~CauseMessage() = default;

        [[nodiscard]]
        virtual std::string what() const noexcept = 0;
    };
}