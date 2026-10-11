// Loads Bybit's instrument lists into the model's registries and prints what one symbol is in
// each category.
//
// Usage: bybit_instruments [--symbol SYMBOL] [category ...]
//   categories: linear, inverse, spot (options are not modelled yet)
//   defaults:   --symbol BTCUSDT linear inverse spot

#include <expected>
#include <format>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "adapter/bybit/instrument/InstrumentLoader.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "connect/https/HttpsClient.h"
#include "io/IOContext.h"
#include "protocol/bybit/Endpoints.h"

namespace {
    namespace api = scoof::bybit;
    namespace adapter = scoof::adapter;

    void print_spec(const scoof::InstrumentSpec& spec, const scoof::Currency& quote) {
        std::println("  tick {}, lot {}, quantity {} to {}", spec.price_increment(), spec.size_increment(), spec.min_quantity(),
                     spec.max_quantity() ? std::format("{}", *spec.max_quantity()) : std::string("unlimited"));
        if (spec.min_notional()) {
            std::println("  at least {} {} an order", *spec.min_notional(), quote.symbol());
        }
    }

    void print(const scoof::Instrument& instrument) {
        std::visit([](const auto& kind) {
            using Kind = std::decay_t<decltype(kind)>;
            const auto& spec = kind.spec();
            if constexpr (std::is_same_v<Kind, scoof::CurrencyPair>) {
                std::println("{}: spot, {} for {}", spec.id().value(), kind.base_currency().symbol(), kind.quote_currency().symbol());
            } else {
                std::println("{}: {} {}, settled in {}", spec.id().value(), kind.inverse() ? "inverse" : "linear",
                             std::is_same_v<Kind, scoof::CryptoPerpetual> ? "perpetual" : "future", kind.settlement_currency().symbol());
                if constexpr (std::is_same_v<Kind, scoof::CryptoFuture>) {
                    std::println("  expires at {} ms", kind.expiration().count());
                }
            }
            print_spec(spec, kind.quote_currency());
        }, instrument);
    }
}

int main(const int argc, char** argv) {
    std::string symbol = "BTCUSDT";
    std::vector<api::Category> categories;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--symbol" && i + 1 < argc) {
            symbol = argv[++i];
        } else if (const auto category = scoof::protocol::parse<api::Category>(arg)) {
            categories.push_back(*category);
        } else {
            std::println(stderr, "usage: bybit_instruments [--symbol SYMBOL] [linear|inverse|spot ...]");
            return 2;
        }
    }
    if (categories.empty()) {
        categories = {api::Category::Linear, api::Category::Inverse, api::Category::Spot};
    }

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::bybit::InstrumentLoader loader(adapter::fetch_with(*http), instruments, currencies);
    int exit_code = 0;
    loader.load(categories, [&](const std::expected<adapter::InstrumentLoadSummary, adapter::bybit::InstrumentLoadError>& outcome) {
        context.stop();
        if (!outcome) {
            exit_code = 1;
            std::println(stderr, "error loading {}: {}", to_string(outcome.error().category), outcome.error().detail);
            return;
        }
        std::println("loaded {} instruments ({} skipped) and {} currencies\n", outcome->loaded, outcome->skipped, currencies.size());
    });
    context.run();
    if (exit_code != 0) {
        return exit_code;
    }

    bool found = false;
    for (const api::Category category: categories) {
        const auto id = adapter::bybit::instrument_id(category, symbol);
        if (const scoof::Instrument* instrument = id ? instruments.find(*id) : nullptr) {
            print(*instrument);
            found = true;
        }
    }
    if (!found) {
        std::println("{} is in none of those categories", symbol);
    }
    return 0;
}
