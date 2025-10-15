#pragma once

#include <memory>
#include <string>

namespace core {
    class BridgeCredentials final {
    public:
        explicit BridgeCredentials(std::string&& secret_key, std::string&& api_key, std::string&& passphrase) noexcept:
            m_secret_key(std::move(secret_key)),
            m_api_key(std::move(api_key)),
            m_passphrase(std::move(passphrase)) {}

        [[nodiscard]]
        std::string_view secret_key() const noexcept {
            return m_secret_key;
        }

        [[nodiscard]]
        std::string_view api_key() const noexcept {
            return m_api_key;
        }

        [[nodiscard]]
        std::string_view passphrase() const noexcept {
            return m_passphrase;
        }

    private:
        std::string m_secret_key;
        std::string m_api_key;
        std::string m_passphrase;
    };
}