#include <cstdlib>
#include <iostream>

#include <boost/asio/co_spawn.hpp>

#include "bin/command/CLIParser.h"
#include "bin/command/Command.h"

#include "net/HttpClient.h"
#include "net/WebSocketClient.h"

#include "connector/okx/OkxConnector.h"
#include "utils/Error.h"

static void exception_handler(const std::exception_ptr& e) {
    if (!e) return;
    try {
        std::rethrow_exception(e);
    } catch (std::exception &ex) {
        std::cerr << "Error: " << ex.what() << std::endl;
    }
}

int main(const int argc, char** argv) {
    error::setup_terminate_handler();
    const auto config = CLIParser::parse(argc, argv);
    if (!config) {
        return EXIT_FAILURE;
    }

    boost::asio::io_context ioc;
    co_spawn(ioc, config.value()->exec(ioc), exception_handler);

    ioc.run();
    return EXIT_SUCCESS;
}