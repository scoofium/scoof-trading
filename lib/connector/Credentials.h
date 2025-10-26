#pragma once

#include <expected>
#include <memory>
#include <string>
#include <iosfwd>

namespace core {
    class Credentials;

    class CredentialError final {
    public:
        enum class Type: std::uint8_t {
            EMPTY_SECRET_KEY,
            EMPTY_API_KEY,
            EMPTY_PASSPHRASE,
            INVALID_FORMAT,
        };

        [[nodiscard]]
        std::string_view what() const noexcept;

        friend std::ostream& operator<<(std::ostream& os, const CredentialError& t);

    private:
        friend class Credentials;

        explicit CredentialError(const Type type) noexcept: m_type(type) {}

        Type m_type;
    };

    class Credentials final {
    public:
        explicit Credentials(std::string&& secret_key, std::string&& api_key, std::string&& passphrase) noexcept:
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

        [[nodiscard]]
        static std::expected<Credentials, CredentialError> load(std::istream &file) noexcept;

    private:
        std::string m_secret_key;
        std::string m_api_key;
        std::string m_passphrase;
    };
}