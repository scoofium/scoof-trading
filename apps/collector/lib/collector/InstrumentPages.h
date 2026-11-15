#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/common/rest/RestFetch.h"
#include "collector/CollectorError.h"
#include "store/recording/RecordingLayout.h"

namespace scoof::collector {
    // The venue's instruments as it answered the feed that loaded them, kept to be saved beside
    // a recording, so that a backtest of it trades the instrument as the venue listed it then,
    // read by the venue's own loader, with nothing to fetch or give by hand. It keeps what the
    // feed fetched anyway, through the RestFetch keeping() gives it: no request of its own.
    //
    // For one thread, the feed's loop, as the RestFetch's handlers are called on it.
    class InstrumentPages final {
    public:
        InstrumentPages() = default;

        // keeping() gives a RestFetch that points at it.
        InstrumentPages(const InstrumentPages&) = delete;
        InstrumentPages& operator=(const InstrumentPages&) = delete;

        // A RestFetch over `fetch` that keeps the body of every successful response to a
        // target starting with `path`, as "/v5/market/instruments-info": a page each target,
        // the latest kept of one fetched again. It must not outlive this.
        [[nodiscard]]
        adapter::RestFetch keeping(adapter::RestFetch fetch, std::string path);

        // The bodies kept of the targets that start with `prefix`, in the order they were first
        // fetched: a list's pages in their order, as a venue's loader reads them back.
        [[nodiscard]]
        std::vector<std::string_view> of(std::string_view prefix) const;

    private:
        std::vector<std::pair<std::string, std::string>> _pages; // target, body
    };

    // Writes `pages` into `directory`, a recording's, as the list saved at `saved`: its
    // instruments_<saved>_<n>.json from 1 on (store/recording/RecordingLayout.h), beside the
    // lists of earlier runs, which are kept. A list saved again the same minute replaces the
    // one there, its pages past the last removed. Each page is written as its .part, and named
    // once every one is, so that a page under its name is whole. Fails for no page, or a file
    // that cannot be written or named, leaving no .part behind.
    [[nodiscard]]
    std::expected<void, CollectorError> save_instruments(const std::filesystem::path& directory, std::span<const std::string_view> pages, store::SavedAt saved);
}
