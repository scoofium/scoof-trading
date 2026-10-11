#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "adapter/common/details/RestResponse.h"
#include "adapter/common/instrument/InstrumentLoadErrc.h"
#include "adapter/common/instrument/InstrumentLoadSummary.h"
#include "adapter/common/rest/RestFetch.h"

namespace scoof::adapter::details {
    // Loads a venue's instrument lists over REST, one after another, each page by page; what
    // each venue's InstrumentLoader does, but read the pages. Runs on the loop the RestFetch
    // calls back on; not thread-safe.
    class ListLoader final {
    public:
        // Why a load stopped, at the `list`th list.
        struct Failure final {
            InstrumentLoadErrc errc = InstrumentLoadErrc::request_failed;
            std::string detail;
            std::size_t list = 0;
        };

        using Done = std::move_only_function<void(std::expected<InstrumentLoadSummary, Failure>)>;

        // The cursor of a list's next page, empty after its last; or why a page is not usable.
        using PageOutcome = std::expected<std::string, RestFailure<InstrumentLoadErrc>>;

        struct Venue final {
            // The target of a page of the `list`th list: its first if `cursor` is empty.
            std::function<std::string(std::size_t list, std::string_view cursor)> target{};
            // Reads `body`, a page of the `list`th list, into the registries, counting what it
            // adds or skips in `summary`.
            std::function<PageOutcome(std::size_t list, std::string_view body, InstrumentLoadSummary& summary)> read{};
        };

        ListLoader(RestFetch fetch, Venue venue);

        // Stops a load in progress, without calling its `done`.
        ~ListLoader();

        ListLoader(const ListLoader&) = delete;
        ListLoader& operator=(const ListLoader&) = delete;

        // Loads `lists` lists, calling `done` once: after the last page of the last, or at the
        // first failure, keeping what was loaded until then. Not while loading().
        void load(std::size_t lists, Done done);

        [[nodiscard]]
        bool loading() const noexcept {
            return _run != nullptr;
        }

    private:
        struct Run;

        void request(const std::shared_ptr<Run>& run);
        void on_page(const std::shared_ptr<Run>& run, const https::HttpsResult& result);
        void finish(const std::shared_ptr<Run>& run, std::expected<InstrumentLoadSummary, Failure> outcome);

        RestFetch _fetch;
        Venue _venue;
        std::shared_ptr<Run> _run; // the load in progress; its fetches hold it weakly
    };
}
