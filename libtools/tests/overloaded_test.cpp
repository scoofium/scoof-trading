// Tests for Overloaded: lambdas as one function object, as std::visit takes them.

#include <gtest/gtest.h>

#include <string>
#include <variant>

#include "tools/OneOf.h"
#include "tools/Overloaded.h"

TEST(OverloadedTest, EachAlternativeGoesToTheLambdaThatTakesIt) {
    const auto describe = [](const std::variant<int, std::string, double>& value) {
        return std::visit(scoof::Overloaded{
            [](const int number) { return "int " + std::to_string(number); },
            [](const std::string& text) { return "text " + text; },
            [](const double) { return std::string("double"); },
        }, value);
    };
    EXPECT_EQ(describe(7), "int 7");
    EXPECT_EQ(describe(std::string("seven")), "text seven");
    EXPECT_EQ(describe(7.0), "double");
}

TEST(OverloadedTest, ALambdaMayChangeWhatItIsGiven) {
    std::variant<int, std::string> value = 1;
    const auto grow = scoof::Overloaded{
        [](int& number) { number += 1; },
        [](std::string& text) { text += "!"; },
    };
    std::visit(grow, value);
    EXPECT_EQ(std::get<int>(value), 2);
    value = std::string("hi");
    std::visit(grow, value);
    EXPECT_EQ(std::get<std::string>(value), "hi!");
}

TEST(OverloadedTest, OneLambdaMayTakeSeveralAlternativesNamed) {
    const auto kind = [](const std::variant<int, long, std::string>& value) {
        return std::visit(scoof::Overloaded{
            [](const scoof::OneOf<int, long> auto&) { return "number"; },
            [](const std::string&) { return "text"; },
        }, value);
    };
    EXPECT_STREQ(kind(1), "number");
    EXPECT_STREQ(kind(1L), "number");
    EXPECT_STREQ(kind(std::string("one")), "text");
}

static_assert(scoof::OneOf<const int&, long, int>);
static_assert(!scoof::OneOf<double, long, int>);
static_assert(!scoof::OneOf<int>); // of none, nothing is one
