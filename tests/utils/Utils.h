#pragma once

#include <exception>
#include <iostream>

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
}