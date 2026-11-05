#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "adapter/common/details/RestResponse.h"
#include "adapter/common/history/HistoryError.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::details {
    [[nodiscard]]
    inline std::unexpected<HistoryError> history_error(const HistoryErrc errc, std::string detail) {
        return std::unexpected(HistoryError{.errc = errc, .detail = std::move(detail)});
    }

    [[nodiscard]]
    inline std::unexpected<HistoryError> history_error(RestFailure<HistoryErrc> failure) {
        return history_error(failure.errc, std::move(failure.detail));
    }

    [[nodiscard]]
    inline bool in_range(const HistoryQuery& query, const std::chrono::milliseconds time) noexcept {
        return (!query.start || time >= *query.start) && (!query.end || time <= *query.end);
    }

    // Of `ticks`, the latest trades a venue keeps, those `query` asks for: in its range, oldest
    // first, and of those the newest `limit`.
    [[nodiscard]]
    inline std::vector<TradeTick> select_trades(std::vector<TradeTick> ticks, const HistoryQuery& query) {
        std::erase_if(ticks, [&](const TradeTick& tick) { return !in_range(query, tick.ts_venue().since_epoch()); });
        std::ranges::stable_sort(ticks, {}, &TradeTick::ts_venue);
        if (query.limit && ticks.size() > *query.limit) {
            ticks.erase(ticks.begin(), ticks.end() - static_cast<std::ptrdiff_t>(*query.limit));
        }
        return ticks;
    }

    // A history loader's requests of one kind, waiting until it is ready or fetching, by id.
    // `Run` is a request's state, with `id`, `started` and `done`, a HistoryDone; fetches hold
    // it weakly, so that a request ended meanwhile is let go.
    template<typename Run>
    class HistoryRuns final {
    public:
        // Keeps `run`, giving it its id.
        void add(const std::shared_ptr<Run>& run) {
            run->id = _next_id++;
            _runs.emplace(run->id, run);
        }

        // The requests not started yet.
        [[nodiscard]]
        std::vector<std::shared_ptr<Run>> waiting() const {
            std::vector<std::shared_ptr<Run>> out;
            for (const auto& [id, run]: _runs) {
                if (!run->started) {
                    out.push_back(run);
                }
            }
            return out;
        }

        // Ends `run` with `outcome`, unless it has ended already.
        template<typename Outcome>
        void finish(const std::shared_ptr<Run>& run, Outcome&& outcome) {
            // Held here, as erasing may drop the map's, which `run` may be.
            const auto held = run;
            if (_runs.erase(held->id) == 0) {
                return;
            }
            std::move(held->done)(std::forward<Outcome>(outcome));
        }

        // Ends every request with `error`; those a `done` makes meanwhile are kept.
        void cancel(const HistoryError& error) {
            auto runs = std::move(_runs);
            _runs.clear();
            for (auto& [id, run]: runs) {
                std::move(run->done)(std::unexpected(error));
            }
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _runs.size();
        }

    private:
        std::uint64_t _next_id = 0;
        std::unordered_map<std::uint64_t, std::shared_ptr<Run>> _runs;
    };
}
