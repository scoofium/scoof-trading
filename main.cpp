#include <boost/asio/co_spawn.hpp>

#include <cstdlib>
#include <iostream>
#include <string>

#include "ta_common.h"
#include "ta_func.h"

#include "bin/cli/Config.h"
#include "net/HttpSession.h"
#include "okx/OkxConnector.h"

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>

//------------------------------------------------------------------------------
static net::awaitable<void> exec(const Config& config) {
    auto session = co_await core::HttpSession::create("eea.okx.com", "443");
    const core::okx::OkxConnector connector(session, config.secret_key(), config.api_key(), config.passphrase());
    const auto res = co_await connector.system_time();
    std::cout << res << std::endl;

    const auto inst = co_await connector.instruments("SPOT");
    std::cout << inst << std::endl;

    const auto currencies = co_await connector.currencies("BTC");
    std::cout << currencies << std::endl;
}

static void exception_handler(const std::exception_ptr& e) {
    if (!e) return;
    try {
        std::rethrow_exception(e);
    } catch (std::exception &ex) {
        std::cerr << "Error: " << ex.what() << "\n";
    }
}

int main(const int argc, char** argv) {
    const auto config = Config::parse(argc, argv);
    if (!config) {
        return EXIT_FAILURE;
    }

    net::io_context ioc;
    net::co_spawn(ioc, exec(config.value()), exception_handler);
    ioc.run();

    TA_Real    closePrice[400];
    TA_Real    out[400];
    TA_Integer outBeg;
    TA_Integer outNbElement;
    /* ... initialize your closing price here... */
    TA_MA(0, 399, &closePrice[0], 30, TA_MAType_SMA, &outBeg, &outNbElement, &out[0]);
    /* The output is displayed here */
    for( int i=0; i < outNbElement; i++ ) {
        printf( "Day %d = %f\n", outBeg+i, out[i] );
    }

    return EXIT_SUCCESS;
}