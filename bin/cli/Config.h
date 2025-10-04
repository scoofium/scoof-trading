#pragma once
#include <optional>
#include <string>


class Config final {
    explicit Config(std::string&& secret_key, std::string&& api_key, std::string&& passphrase) noexcept:
        m_secret_key(std::move(secret_key)),
        m_api_key(std::move(api_key)),
        m_passphrase(std::move(passphrase)) {}

public:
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

    static std::optional<Config> parse(int argc, char** argv);

private:
    static std::optional<Config> parse_json(const std::string& filename);

    std::string m_secret_key;
    std::string m_api_key;
    std::string m_passphrase;
};