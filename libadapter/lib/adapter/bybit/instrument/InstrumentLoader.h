#pragma once

#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/parser/RestParser.h"
#include "adapter/common/details/ListLoader.h"
#include "adapter/common/instrument/InstrumentLoadSummary.h"
#include "adapter/common/instrument/SavedInstrumentsError.h"
#include "adapter/common/rest/RestFetch.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::adapter::bybit {
    // Loads Bybit's instruments over REST into the model's registries: every page of each
    // category asked for, with ids made by instrument_id(). Currencies the registry does not
    // know yet are added at a default precision. Runs on the loop the RestFetch calls back on;
    // not thread-safe.
    class InstrumentLoader final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, InstrumentLoadError>)>;

        // `instruments` and `currencies` must outlive the loader. Destroying it stops a load in
        // progress, without calling its `done`.
        InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies);

        // Loads `categories` one after another, calling `done` once: after the last page, or at
        // the first failure, keeping what was loaded until then. Options are skipped, as the
        // model has no type for them yet. Not while loading().
        void load(std::span<const scoof::bybit::Category> categories, Done done);

        // Reads `pages`, the bodies of responses to the instruments request of `category` saved
        // earlier, into the registries, as load() does those it fetches: for what runs without
        // the venue, as a backtest. Every page given is read, whatever cursor it ends with. Why
        // not, at the first that is not such a response, keeping what was read until then. It
        // fetches nothing, so the loader needs no RestFetch for it.
        [[nodiscard]]
        std::expected<InstrumentLoadSummary, SavedInstrumentsError> read_saved(scoof::bybit::Category category, std::span<const std::string_view> pages);

        [[nodiscard]]
        bool loading() const noexcept {
            return _lists.loading();
        }

    private:
        adapter::details::ListLoader::PageOutcome read(scoof::bybit::Category category, std::string_view body, InstrumentLoadSummary& summary);

        Instruments& _instruments;
        Currencies& _currencies;
        scoof::bybit::RestParser _parser;
        std::vector<scoof::bybit::Category> _categories; // of the load in progress
        adapter::details::ListLoader _lists;
    };
}
