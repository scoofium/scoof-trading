// Loads OKX's instrument lists into the model's registries and prints what one or more
// instruments are, with what a contract of each linear swap and future is worth.
//
// Usage: okx_instruments [--id INST_ID ...] [type ...]
//   types:    spot, swap, futures (margin is spot again; options are not modelled yet)
//   defaults: --id BTC-USDT --id BTC-USDT-SWAP --id BTC-USD-SWAP spot swap futures

#include <algorithm>
#include <cctype>
#include <expected>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/instrument/Symbology.h"
#include "connect/https/HttpsClient.h"
#include "io/IOContext.h"
#include "protocol/okx/Endpoints.h"

namespace {
    namespace api = scoof::okx;
    namespace adapter = scoof::adapter;

    void print_spec(const scoof::InstrumentSpec& spec, const scoof::Currency& quote) {
        std::println("  tick {}, lot {}, quantity {} to {}", spec.price_increment(), spec.size_increment(), spec.min_quantity(),
                     spec.max_quantity() ? std::format("{}", *spec.max_quantity()) : std::string("unlimited"));
        if (spec.min_notional()) {
            std::println("  at least {} {} an order", *spec.min_notional(), quote.symbol());
        }
    }

    void print(const scoof::Instrument& instrument, const adapter::okx::ContractSizes& sizes, const std::string_view inst_id) {
        std::visit([&](const auto& kind) {
            using Kind = std::decay_t<decltype(kind)>;
            const auto& spec = kind.spec();
            if constexpr (std::is_same_v<Kind, scoof::CurrencyPair>) {
                std::println("{}: spot, {} for {}", spec.id().value(), kind.base_currency().symbol(), kind.quote_currency().symbol());
            } else {
                std::println("{}: {} {}, settled in {}", spec.id().value(), kind.inverse() ? "inverse" : "linear",
                             std::is_same_v<Kind, scoof::CryptoPerpetual> ? "swap" : "future", kind.settlement_currency().symbol());
                if constexpr (std::is_same_v<Kind, scoof::CryptoFuture>) {
                    std::println("  expires at {} ms", kind.expiration().count());
                }
                // OKX sizes contracts; the model sizes linear ones in the base currency.
                if (const auto per_contract = sizes.find(inst_id)) {
                    std::println("  a contract is {} {}: sizes below are in {}", *per_contract, kind.base_currency().symbol(), kind.base_currency().symbol());
                } else {
                    std::println("  sizes below are in contracts");
                }
            }
            print_spec(spec, kind.quote_currency());
        }, instrument);
    }

    // `arg` as an instrument type, in any case: "swap" is OKX's "SWAP".
    std::optional<api::InstType> inst_type(const std::string_view arg) {
        std::string upper(arg);
        std::ranges::transform(upper, upper.begin(), [](const unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return scoof::protocol::parse<api::InstType>(upper);
    }
}

int main(const int argc, char** argv) {
    std::vector<std::string> ids;
    std::vector<api::InstType> types;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--id" && i + 1 < argc) {
            ids.emplace_back(argv[++i]);
        } else if (const auto type = inst_type(arg); type && *type != api::InstType::Margin && *type != api::InstType::Option) {
            types.push_back(*type);
        } else {
            std::println(stderr, "usage: okx_instruments [--id INST_ID ...] [spot|swap|futures ...]");
            return 2;
        }
    }
    if (ids.empty()) {
        ids = {"BTC-USDT", "BTC-USDT-SWAP", "BTC-USD-SWAP"};
    }
    if (types.empty()) {
        types = {api::InstType::Spot, api::InstType::Swap, api::InstType::Futures};
    }

    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
    if (!http) {
        std::println(stderr, "error: {}", http.error().message());
        return 1;
    }

    scoof::Instruments instruments;
    scoof::Currencies currencies;
    adapter::okx::ContractSizes sizes;
    adapter::okx::InstrumentLoader loader(adapter::fetch_with(*http), instruments, currencies, sizes);
    int exit_code = 0;
    loader.load(types, [&](const std::expected<adapter::InstrumentLoadSummary, adapter::okx::InstrumentLoadError>& outcome) {
        context.stop();
        if (!outcome) {
            exit_code = 1;
            std::println(stderr, "error loading {}: {}", to_string(outcome.error().inst_type), outcome.error().detail);
            return;
        }
        std::println("loaded {} instruments ({} skipped) and {} currencies; {} linear contracts\n", outcome->loaded, outcome->skipped, currencies.size(),
                     sizes.size());
    });
    context.run();
    if (exit_code != 0) {
        return exit_code;
    }

    for (const auto& inst_id: ids) {
        const auto id = adapter::okx::instrument_id(inst_id);
        if (const scoof::Instrument* instrument = id ? instruments.find(*id) : nullptr) {
            print(*instrument, sizes, inst_id);
        } else {
            std::println("{}: not among the instruments loaded", inst_id);
        }
    }
    return 0;
}
