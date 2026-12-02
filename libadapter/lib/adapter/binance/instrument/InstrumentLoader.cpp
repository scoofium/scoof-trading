#include "adapter/binance/instrument/InstrumentLoader.h"

#include <format>
#include <string>
#include <utility>

#include "adapter/binance/details/InstrumentConverter.h"
#include "adapter/binance/protocol/Endpoints.h"

namespace scoof::adapter::binance {
    namespace api = scoof::binance;

    InstrumentLoader::InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies):
        _instruments(instruments),
        _currencies(currencies),
        _lists(std::move(fetch), {
            .target = [](std::size_t, std::string_view) { return std::string(api::EXCHANGE_INFO_TARGET); },
            .read = [this](std::size_t, const std::string_view body, InstrumentLoadSummary& summary) { return read(body, summary); },
        }) {}

    void InstrumentLoader::load(Done done) {
        _lists.load(1, [done = std::move(done)](std::expected<InstrumentLoadSummary, adapter::details::ListLoader::Failure> outcome) mutable {
            if (!outcome) {
                auto& failure = outcome.error();
                return done(std::unexpected(InstrumentLoadError{.errc = failure.errc, .detail = std::move(failure.detail)}));
            }
            done(*outcome);
        });
    }

    std::expected<InstrumentLoadSummary, SavedInstrumentsError> InstrumentLoader::read_saved(const std::string_view response) {
        InstrumentLoadSummary summary;
        if (const auto cursor = read(response, summary); !cursor) {
            return std::unexpected(SavedInstrumentsError{.errc = cursor.error().errc, .response = 0, .detail = cursor.error().detail});
        }
        return summary;
    }

    adapter::details::ListLoader::PageOutcome InstrumentLoader::read(const std::string_view body, InstrumentLoadSummary& summary) {
        const auto parsed = _parser.exchange_info(body);
        const auto info = adapter::details::response_of<InstrumentLoadErrc>(parsed, [](const auto& response) {
            return std::format("code {}: {}", response.code, response.msg);
        });
        if (!info) {
            return std::unexpected(info.error());
        }
        for (const api::SymbolInfo& symbol: (*info)->result.symbols) {
            const auto symbols = details::currency_symbols(symbol);
            auto instrument = adapter::details::add_currencies(_currencies, symbols) ? details::to_instrument(symbol, _currencies)
                                                                                      : std::unexpected(details::SkipReason::invalid);
            if (instrument) {
                _instruments.add(std::move(*instrument));
                ++summary.loaded;
            } else {
                ++summary.skipped;
            }
        }
        return std::string(); // the one page: no cursor of a next
    }
}
