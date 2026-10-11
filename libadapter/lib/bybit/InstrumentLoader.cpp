#include "InstrumentLoader.h"

#include <format>
#include <utility>

#include "bybit/Endpoints.h"
#include "bybit/details/InstrumentConverter.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    InstrumentLoader::InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies):
        _instruments(instruments),
        _currencies(currencies),
        _lists(std::move(fetch), {
            .target = [this](const std::size_t list, const std::string_view cursor) { return api::instruments_info_target(_categories[list], cursor); },
            .read = [this](const std::size_t list, const std::string_view body, InstrumentLoadSummary& summary) { return read(_categories[list], body, summary); },
        }) {}

    void InstrumentLoader::load(const std::span<const api::Category> categories, Done done) {
        _categories.assign(categories.begin(), categories.end());
        _lists.load(_categories.size(), [this, done = std::move(done)](std::expected<InstrumentLoadSummary, adapter::details::ListLoader::Failure> outcome) mutable {
            if (!outcome) {
                auto& failure = outcome.error();
                return done(std::unexpected(InstrumentLoadError{.errc = failure.errc, .category = _categories[failure.list], .detail = std::move(failure.detail)}));
            }
            done(*outcome);
        });
    }

    std::expected<InstrumentLoadSummary, std::string> InstrumentLoader::read_saved(const api::Category category, const std::span<const std::string_view> pages) {
        InstrumentLoadSummary summary;
        for (const std::string_view page: pages) {
            if (const auto cursor = read(category, page, summary); !cursor) {
                return std::unexpected(cursor.error().detail);
            }
        }
        return summary;
    }

    adapter::details::ListLoader::PageOutcome InstrumentLoader::read(const api::Category category, const std::string_view body, InstrumentLoadSummary& summary) {
        const auto parsed = _parser.instruments(body);
        const auto page = adapter::details::response_of<InstrumentLoadErrc>(parsed, [](const auto& response) {
            return std::format("retCode {}: {}", response.ret_code, response.ret_msg);
        });
        if (!page) {
            return std::unexpected(page.error());
        }
        const auto& result = (*page)->result;
        for (const api::InstrumentInfo& info: result.instruments) {
            const auto symbols = details::currency_symbols(info);
            auto instrument = adapter::details::add_currencies(_currencies, symbols) ? details::to_instrument(category, info, _currencies)
                                                                                      : std::unexpected(details::SkipReason::invalid);
            if (instrument) {
                _instruments.add(std::move(*instrument));
                ++summary.loaded;
            } else {
                ++summary.skipped;
            }
        }
        return result.next_page_cursor;
    }
}
