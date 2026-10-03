#pragma once

#include "CryptoFuture.h"
#include <deque>
#include <utility>

namespace scoof {
    class Instruments final {
    public:
        template<typename ...Args>
        [[nodiscard]]
        const CryptoFuture* crypto_future(Args&&... args) {
            return &_instruments.emplace_back(std::forward<Args>(args)...);
        }

    private:
        std::deque<CryptoFuture> _instruments;
    };
}