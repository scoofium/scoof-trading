#pragma once

#include <exception>
#include <iostream>

#include "connector/Credentials.h"

namespace utils {
    static void exception_handler(const std::exception_ptr& e) {
        if (!e) return;
        try {
            std::rethrow_exception(e);
        } catch (std::exception &ex) {
            std::cerr << "Error: " << ex.what() << std::endl;
            BOOST_TEST(false);
        }
    }

    [[maybe_unused]]
    static core::Credentials load_credentials(std::string_view env) {
        const auto credential_file = std::getenv(env.data());
        std::ifstream file(credential_file);
        if (!file.is_open()) {
            const auto filename = credential_file == nullptr ? "NULL" : credential_file;
            throw std::runtime_error(std::format("Cannot open: {}", filename));
        }
        auto credentials = core::Credentials::load(file);
        if (!credentials.has_value()) {
            throw std::runtime_error(std::format("Cannot parse credentials: {}", credentials.error().what()));
        }

        return std::move(credentials.value());
    }
}
