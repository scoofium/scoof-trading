#define BOOST_TEST_MODULE backtesting

#include <algo/candle/OhlcvCsvFile.h>
#include <boost/test/included/unit_test.hpp>

#include "algo/candle/Candles.h"
#include "utils/Timestamp.h"

BOOST_AUTO_TEST_SUITE(backtesting)

BOOST_AUTO_TEST_CASE(serialize_and_parse_timestamp) {
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(core::timestamp::timestamp_ms());
    const auto now_as_str = core::timestamp::timestamp_to_string(now);
    const auto parsed = core::timestamp::string_to_timestamp(now_as_str);
    BOOST_CHECK_EQUAL(parsed.value(), now);
}

BOOST_AUTO_TEST_CASE(parse_data) {
    std::ifstream file("test_resources/history_10m.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    BOOST_CHECK_EQUAL(candle.size(), 600UL);

    std::ostringstream buffer0;
    core::algo::OhlcvCsvFile::save(candle, buffer0);

    std::ifstream file0("test_resources/history_10m.csv");
    std::ostringstream buffer;
    buffer << file0.rdbuf();

    const auto b0 = buffer.str();
    const auto b1 = buffer0.str();
    BOOST_CHECK_EQUAL(b0, b1);
}

BOOST_AUTO_TEST_CASE(parse_header_only) {
    std::ifstream file("test_resources/header_only.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file).value();
    file.close();

    BOOST_CHECK_EQUAL(candle.size(), 0UL);

    std::ostringstream buffer0;
    core::algo::OhlcvCsvFile::save(candle, buffer0);

    std::ifstream file0("test_resources/header_only.csv");
    std::ostringstream buffer;
    buffer << file0.rdbuf();

    const auto b0 = buffer.str();
    const auto b1 = buffer0.str();
    BOOST_CHECK_EQUAL(b0, b1);
}

BOOST_AUTO_TEST_CASE(parse_empty_only) {
    std::ifstream file("test_resources/empty.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file);
    file.close();

    BOOST_CHECK(candle.has_value());
}

BOOST_AUTO_TEST_CASE(parse_error1) {
    std::ifstream file("test_resources/error1.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file);
    file.close();
    BOOST_CHECK(candle.error().type() == core::algo::OhlcvCsvFileError::Type::INVALID_TIMESTAMP);
}

BOOST_AUTO_TEST_CASE(parse_error2) {
    std::ifstream file("test_resources/error2.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file);
    file.close();
    BOOST_CHECK(candle.error().type() == core::algo::OhlcvCsvFileError::Type::INVALID_OHCLV);
}

BOOST_AUTO_TEST_CASE(parse_error3) {
    std::ifstream file("test_resources/error3.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file);
    file.close();
    BOOST_CHECK(candle.error().type() == core::algo::OhlcvCsvFileError::Type::INVALID_OHCLV);
}

BOOST_AUTO_TEST_CASE(parse_error4) {
    std::ifstream file("test_resources/error4.csv");
    BOOST_REQUIRE(file.is_open());
    const auto candle = core::algo::OhlcvCsvFile::load(file);
    file.close();
    BOOST_CHECK(candle.error().type() == core::algo::OhlcvCsvFileError::Type::INVALID_OHCLV);
}

BOOST_AUTO_TEST_SUITE_END();