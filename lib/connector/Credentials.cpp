#include "Credentials.h"

#include <boost/json/parse.hpp>


namespace core {
    std::string_view CredentialError::what() const noexcept {
        switch (m_type) {
            case Type::EMPTY_SECRET_KEY: return "secret key is empty";
            case Type::EMPTY_API_KEY:    return "api key is empty";
            case Type::EMPTY_PASSPHRASE: return "passphrase is empty";
            case Type::INVALID_FORMAT:   return "invalid format";
            default: std::unreachable();
        }
    }

    std::ostream& operator<<(std::ostream& os, const CredentialError& t) {
        return os << t.what();
    }

    static constexpr std::string SECRET_KEY_FIELD = "secret-key";
    static constexpr std::string API_KEY_FIELD = "api-key";
    static constexpr std::string PASSPHRASE_FIELD = "passphrase";

    std::expected<Credentials, CredentialError> Credentials::load(std::istream &file) noexcept {
        const auto json_file = boost::json::parse(file);
        if (!json_file.is_object()) {
            return std::unexpected(CredentialError(CredentialError::Type::INVALID_FORMAT));
        }

        const auto& json_obj = json_file.as_object();
        if (!json_obj.contains(SECRET_KEY_FIELD)) {
            return std::unexpected(CredentialError(CredentialError::Type::EMPTY_SECRET_KEY));
        }
        if (!json_obj.contains(API_KEY_FIELD)) {
            return std::unexpected(CredentialError(CredentialError::Type::EMPTY_API_KEY));
        }
        if (!json_obj.contains(PASSPHRASE_FIELD)) {
            return std::unexpected(CredentialError(CredentialError::Type::EMPTY_PASSPHRASE));
        }

        const auto& secret_key = json_obj.at(SECRET_KEY_FIELD).as_string();
        const auto& api_key = json_obj.at(API_KEY_FIELD).as_string();
        const auto& passphrase = json_obj.at(PASSPHRASE_FIELD).as_string();
        return Credentials(secret_key.data(), api_key.data(), passphrase.data());
    }
}