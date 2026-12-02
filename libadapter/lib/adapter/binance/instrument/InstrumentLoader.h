#pragma once

#include <expected>
#include <functional>
#include <string_view>

#include "adapter/binance/instrument/InstrumentLoadError.h"
#include "adapter/binance/protocol/parser/RestParser.h"
#include "adapter/common/details/ListLoader.h"
#include "adapter/common/instrument/InstrumentLoadSummary.h"
#include "adapter/common/instrument/SavedInstrumentsError.h"
#include "adapter/common/rest/RestFetch.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::adapter::binance {
    // Loads Binance's USDⓈ-M contracts over REST into the model's registries, all of them in one
    // response of exchangeInfo, with ids made by instrument_id(). Currencies the registry does
    // not know yet are added at a default precision. Runs on the loop the RestFetch calls back
    // on; not thread-safe.
    class InstrumentLoader final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, InstrumentLoadError>)>;

        // `instruments` and `currencies` must outlive the loader. Destroying it stops a load in
        // progress, without calling its `done`.
        InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies);

        // Loads the contracts, calling `done` once. Not while loading().
        void load(Done done);

        // Reads `response`, the body of an exchangeInfo response saved earlier, into the
        // registries, as load() does the one it fetches: for what runs without the venue, as a
        // backtest. Why not, if it is not such a response. It fetches nothing, so the loader
        // needs no RestFetch for it.
        [[nodiscard]]
        std::expected<InstrumentLoadSummary, SavedInstrumentsError> read_saved(std::string_view response);

        [[nodiscard]]
        bool loading() const noexcept {
            return _lists.loading();
        }

    private:
        adapter::details::ListLoader::PageOutcome read(std::string_view body, InstrumentLoadSummary& summary);

        Instruments& _instruments;
        Currencies& _currencies;
        scoof::binance::RestParser _parser;
        adapter::details::ListLoader _lists;
    };
}
