// Loads Binance's USDⓈ-M contracts into the model's registries and prints what one or more
// symbols are. Binance lists them all in one response, perpetuals and dated futures alike; the
// futures are skipped, as the model has none.
//
// Usage: binance_instruments [--testnet] [SYMBOL ...]
//   defaults: BTCUSDT ETHUSDT BTCUSDC

#include <expected>
#include <format>
#include <print>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "adapter/binance/Environment.h"
#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/binance/instrument/Symbology.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "tools/Overloaded.h"

namespace {
    namespace adapter = scoof::adapter;

    void print_spec(const scoof::InstrumentSpec& spec, const scoof::Currency& quote) {
        std::println("  tick {}, lot {}, quantity {} to {}", spec.price_increment(), spec.size_increment(), spec.min_quantity(),
                     spec.max_quantity() ? std::format("{}", *spec.max_quantity()) : std::string("unlimited"));
        if (spec.min_notional()) {
            std::println("  at least {} {} an order", *spec.min_notional(), quote.symbol());
        }
    }

    // A pair is printed too, though Binance's USDⓈ-M API lists none: a kind of instrument the
    // model gains then fails to compile here until it is printed.
    void print(const scoof::Instrument& instrument) {
        std::visit(scoof::Overloaded{
            [](const scoof::CurrencyPair& pair) {
                std::println("{}: spot, {} for {}", pair.spec().id().value(), pair.base_currency().symbol(), pair.quote_currency().symbol());
                print_spec(pair.spec(), pair.quote_currency());
            },
            [](const scoof::CryptoPerpetual& perpetual) {
                std::println("{}: linear perpetual, settled in {}", perpetual.spec().id().value(), perpetual.settlement_currency().symbol());
                // Binance sizes its contracts in the base currency already: a contract is one of it.
                std::println("  a contract is {} {}", perpetual.contract_size(), perpetual.base_currency().symbol());
                print_spec(perpetual.spec(), perpetual.quote_currency());
            },
        }, instrument);
    }
}

int main(const int argc, char** argv) {
    adapter::Environment environment = adapter::Environment::mainnet;
    std::vector<std::string> symbols;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--testnet") {
            environment = adapter::Environment::testnet;
        } else if (!arg.starts_with("--")) {
            symbols.emplace_back(arg);
        } else {
            std::println(stderr, "usage: binance_instruments [--testnet] [SYMBOL ...]");
            return 2;
        }
    }
    if (symbols.empty()) {
        symbols = {"BTCUSDT", "ETHUSDT", "BTCUSDC"};
    }

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(adapter::binance::rest_host(environment))});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::binance::InstrumentLoader loader(adapter::fetch_with(*http), instruments, currencies);
    int exit_code = 0;
    loader.load([&](const std::expected<adapter::InstrumentLoadSummary, adapter::binance::InstrumentLoadError>& outcome) {
        context.stop();
        if (!outcome) {
            exit_code = 1;
            std::println(stderr, "error loading the contracts: {}", outcome.error().detail);
            return;
        }
        std::println("loaded {} instruments ({} skipped) and {} currencies\n", outcome->loaded, outcome->skipped, currencies.size());
    });
    context.run();
    if (exit_code != 0) {
        return exit_code;
    }

    for (const auto& symbol: symbols) {
        const auto id = adapter::binance::instrument_id(symbol);
        if (const scoof::Instrument* instrument = id ? instruments.find(*id) : nullptr) {
            print(*instrument);
        } else {
            std::println("{}: not among the instruments loaded", symbol);
        }
    }
    return 0;
}
