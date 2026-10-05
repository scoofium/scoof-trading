#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <span>

#include "common/InstrumentLoadSummary.h"
#include "common/RestFetch.h"
#include "domain/Currencies.h"
#include "instrument/Instruments.h"
#include "okx/ContractSizes.h"
#include "okx/InstrumentLoadError.h"
#include "okx/enums/InstType.h"

namespace scoof::adapter::okx {
    // Loads OKX's instruments over REST into the model's registries: the list of each type asked
    // for, with ids made by instrument_id(), and what a contract of each linear swap and future
    // is worth into `contract_sizes`. Currencies the registry does not know yet are added at a
    // default precision. Runs on the loop the RestFetch calls back on; not thread-safe.
    class InstrumentLoader final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, InstrumentLoadError>)>;

        // The registries must outlive the loader.
        InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes);

        // Stops a load in progress, without calling its `done`.
        ~InstrumentLoader();

        InstrumentLoader(const InstrumentLoader&) = delete;
        InstrumentLoader& operator=(const InstrumentLoader&) = delete;

        // Loads `types` one after another, calling `done` once: after the last, or at the first
        // failure, keeping what was loaded until then. Margin and options are skipped, see
        // to_instrument(). Not while loading().
        void load(std::span<const scoof::okx::InstType> types, Done done);

        [[nodiscard]]
        bool loading() const noexcept {
            return _run != nullptr;
        }

    private:
        struct Run;

        static void request(const std::shared_ptr<Run>& run);
        static void on_list(const std::shared_ptr<Run>& run, https::HttpsResult result);
        static void finish(const std::shared_ptr<Run>& run, std::expected<InstrumentLoadSummary, InstrumentLoadError> outcome);

        RestFetch _fetch;
        Instruments& _instruments;
        Currencies& _currencies;
        ContractSizes& _contract_sizes;
        std::shared_ptr<Run> _run; // the load in progress; its fetches hold it weakly
    };
}
