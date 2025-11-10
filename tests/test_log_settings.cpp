#define BOOST_TEST_MODULE log_pairs

#include <boost/test/included/unit_test.hpp>

#include "../bin/command/LogSettings.h"

BOOST_AUTO_TEST_SUITE(log_pairs)

BOOST_AUTO_TEST_CASE(simple_pair) {
    const auto log_settings = LogSettings::parse_pairs("level=4");
    BOOST_CHECK(log_settings.has_value());

    BOOST_CHECK_EQUAL(log_settings.value().level().level, 4UL);
}

BOOST_AUTO_TEST_CASE(two_pair) {
    const auto log_settings = LogSettings::parse_pairs("level=4,file=test.txt");
    BOOST_CHECK(log_settings.has_value());

    BOOST_CHECK_EQUAL(log_settings.value().level().level, 4UL);
    BOOST_CHECK_EQUAL(log_settings.value().file().name, "test.txt");
}

BOOST_AUTO_TEST_CASE(wrong_key) {
    const auto log_settings = LogSettings::parse_pairs("wrong=4,file=test.txt");
    BOOST_CHECK(log_settings.error().type() == LogParseError::Type::UNKNOWN_KEY);
}

BOOST_AUTO_TEST_CASE(wrong_format1) {
    const auto log_settings = LogSettings::parse_pairs("level=");
    BOOST_CHECK(log_settings.error().type() == LogParseError::Type::INVALID_FORMAT);
}

BOOST_AUTO_TEST_CASE(wrong_format2) {
    const auto log_settings = LogSettings::parse_pairs("file=");
    BOOST_CHECK(log_settings.error().type() == LogParseError::Type::INVALID_FORMAT);
}

BOOST_AUTO_TEST_SUITE_END();