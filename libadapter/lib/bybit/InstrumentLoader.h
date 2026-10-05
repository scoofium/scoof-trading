#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <span>

#include "bybit/InstrumentLoadError.h"
#include "bybit/enums/Category.h"
#include "common/InstrumentLoadSummary.h"
#include "common/RestFetch.h"
#include "domain/Currencies.h"
#include "instrument/Instruments.h"

namespace scoof::adapter::bybit {
    // Loads Bybit's instruments over REST into the model's registries: every page of each
    // category asked for, with ids made by instrument_id(). Currencies the registry does not
    // know yet are added at a default precision. Runs on the loop the RestFetch calls back on;
    // not thread-safe.
    class InstrumentLoader final {
    public:
        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, InstrumentLoadError>)>;

        // `instruments` and `currencies` must outlive the loader.
        InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies);

        // Stops a load in progress, without calling its `done`.
        ~InstrumentLoader();

        InstrumentLoader(const InstrumentLoader&) = delete;
        InstrumentLoader& operator=(const InstrumentLoader&) = delete;

        // Loads `categories` one after another, calling `done` once: after the last page, or at
        // the first failure, keeping what was loaded until then. Options are skipped, as the
        // model has no type for them yet. Not while loading().
        void load(std::span<const scoof::bybit::Category> categories, Done done);

        [[nodiscard]]
        bool loading() const noexcept {
            return _run != nullptr;
        }

    private:
        struct Run;

        static void request(const std::shared_ptr<Run>& run);
        static void on_page(const std::shared_ptr<Run>& run, https::HttpsResult result);
        static void finish(const std::shared_ptr<Run>& run, std::expected<InstrumentLoadSummary, InstrumentLoadError> outcome);

        RestFetch _fetch;
        Instruments& _instruments;
        Currencies& _currencies;
        std::shared_ptr<Run> _run; // the load in progress; its fetches hold it weakly
    };
}
