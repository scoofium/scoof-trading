#pragma once

#include <expected>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

#include "adapter/common/details/ListLoader.h"
#include "adapter/common/instrument/InstrumentLoadSummary.h"
#include "adapter/common/instrument/SavedInstrumentsError.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"
#include "protocol/okx/enums/InstType.h"
#include "protocol/okx/parser/RestParser.h"

namespace scoof::adapter::okx {
    // Loads OKX's instruments over REST into the model's registries: the list of each type asked
    // for, with ids made by instrument_id(), and what a contract of each linear swap and future
    // is worth into `contract_sizes`. Currencies the registry does not know yet are added at a
    // default precision. Runs on the loop the RestFetch calls back on; not thread-safe.
    class InstrumentLoader final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, InstrumentLoadError>)>;

        // The registries must outlive the loader. Destroying it stops a load in progress, without
        // calling its `done`.
        InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes);

        // Loads `types` one after another, calling `done` once: after the last, or at the first
        // failure, keeping what was loaded until then. Margin and options are skipped, see
        // to_instrument(). Not while loading().
        void load(std::span<const scoof::okx::InstType> types, Done done);

        // Reads `lists`, the bodies of responses to the instruments request saved earlier, of
        // whatever types, into the registries, as load() does those it fetches: for what runs
        // without the venue, as a backtest. Why not, at the first that is not such a response,
        // keeping what was read until then. It fetches nothing, so the loader needs no RestFetch
        // for it.
        [[nodiscard]]
        std::expected<InstrumentLoadSummary, SavedInstrumentsError> read_saved(std::span<const std::string_view> lists);

        [[nodiscard]]
        bool loading() const noexcept {
            return _lists.loading();
        }

    private:
        adapter::details::ListLoader::PageOutcome read(std::string_view body, InstrumentLoadSummary& summary);

        Instruments& _instruments;
        Currencies& _currencies;
        ContractSizes& _contract_sizes;
        scoof::okx::RestParser _parser;
        std::vector<scoof::okx::InstType> _types; // of the load in progress
        adapter::details::ListLoader _lists;
    };
}
