#pragma once

#include <source_location>
#include <string>
#include <format>
#include <cstdint>

namespace mlang::error {
    [[noreturn]]
    void assert0(std::string_view condition, std::source_location loc, const std::string& msg);

    void setup_terminate_handler();
}

#ifndef NDEBUG
#define assertion(condition, ...) if (!(condition)) { error::assert0(#condition, std::source_location::current(), std::format(__VA_ARGS__)); }
#define assumption(condition) assertion(condition, "precondition"); [[assume(condition)]];
#else
#define assertion(condition, ...)
#define assumption(condition, ...) [[assume(condition)]];
#endif