#include "adapter/okx/instrument/InstrumentLoader.h"

#include <format>
#include <string>
#include <utility>

#include "adapter/okx/details/InstrumentConverter.h"
#include "protocol/okx/Endpoints.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    InstrumentLoader::InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes):
        _instruments(instruments),
        _currencies(currencies),
        _contract_sizes(contract_sizes),
        _lists(std::move(fetch), {
            // OKX sends each type's list whole, without pages.
            .target = [this](const std::size_t list, std::string_view) { return api::instruments_target(_types[list]); },
            .read = [this](std::size_t, const std::string_view body, InstrumentLoadSummary& summary) { return read(body, summary); },
        }) {}

    void InstrumentLoader::load(const std::span<const api::InstType> types, Done done) {
        _types.assign(types.begin(), types.end());
        _lists.load(_types.size(), [this, done = std::move(done)](std::expected<InstrumentLoadSummary, adapter::details::ListLoader::Failure> outcome) mutable {
            if (!outcome) {
                auto& failure = outcome.error();
                return done(std::unexpected(InstrumentLoadError{.errc = failure.errc, .inst_type = _types[failure.list], .detail = std::move(failure.detail)}));
            }
            done(*outcome);
        });
    }

    std::expected<InstrumentLoadSummary, SavedInstrumentsError> InstrumentLoader::read_saved(const std::span<const std::string_view> lists) {
        InstrumentLoadSummary summary;
        for (std::size_t i = 0; i < lists.size(); ++i) {
            if (const auto read_list = read(lists[i], summary); !read_list) {
                return std::unexpected(SavedInstrumentsError{.errc = read_list.error().errc, .response = i, .detail = read_list.error().detail});
            }
        }
        return summary;
    }

    adapter::details::ListLoader::PageOutcome InstrumentLoader::read(const std::string_view body, InstrumentLoadSummary& summary) {
        const auto parsed = _parser.instruments(body);
        const auto list = adapter::details::response_of<InstrumentLoadErrc>(parsed, [](const auto& response) {
            return std::format("code {}: {}", response.code, response.msg);
        });
        if (!list) {
            return std::unexpected(list.error());
        }
        for (const api::InstrumentInfo& info: (*list)->data) {
            const auto symbols = details::currency_symbols(info);
            auto instrument = adapter::details::add_currencies(_currencies, symbols) ? details::to_instrument(info, _currencies)
                                                                                      : std::unexpected(details::SkipReason::invalid);
            if (!instrument) {
                ++summary.skipped;
                continue;
            }
            // Before the instrument, so that nothing finds one without the other.
            if (const auto per_contract = details::base_per_contract(info)) {
                _contract_sizes.set(info.inst_id, *per_contract);
            } else {
                _contract_sizes.erase(info.inst_id);
            }
            _instruments.add(std::move(*instrument));
            ++summary.loaded;
        }
        return std::string(); // the last page
    }
}
