#define BOOST_TEST_MODULE indicators

#include <boost/test/included/unit_test.hpp>

#include "algo/indicators/Indicator.h"
#include "algo/indicators/Rsi.h"

BOOST_AUTO_TEST_SUITE(indicators)

BOOST_AUTO_TEST_CASE(rsi, *boost::unit_test::disabled()) {
    std::vector prices = {
        44.34, 44.09, 44.15, 43.61, 44.33, 44.83, 45.10, 45.42,
        45.84, 46.08, 45.89, 46.03, 45.61, 46.28, 46.28, 46.00,
        46.03, 46.41, 46.22, 45.64, 46.21
    };

    core::indicator::Rsi rsi(14);
    const auto v = rsi.eval(prices);
    BOOST_CHECK_EQUAL(v, 71.80241065);
}
BOOST_AUTO_TEST_SUITE_END();