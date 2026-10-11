#include "adapter/common/details/ListLoader.h"

#include <cassert>
#include <utility>

namespace scoof::adapter::details {
    struct ListLoader::Run final {
        std::size_t lists = 0;
        std::size_t list = 0; // the list being loaded
        std::string cursor{}; // of its next page; empty for the first
        InstrumentLoadSummary summary{};
        Done done{};
    };

    ListLoader::ListLoader(RestFetch fetch, Venue venue):
        _fetch(std::move(fetch)),
        _venue(std::move(venue)) {}

    ListLoader::~ListLoader() = default;

    void ListLoader::load(const std::size_t lists, Done done) {
        assert(!loading() && "a load started while another runs");
        _run = std::make_shared<Run>(Run{.lists = lists, .done = std::move(done)});
        if (lists == 0) {
            return finish(_run, InstrumentLoadSummary{});
        }
        request(_run);
    }

    void ListLoader::request(const std::shared_ptr<Run>& run) {
        const std::weak_ptr<Run> weak = run;
        _fetch(_venue.target(run->list, run->cursor), [this, weak](const https::HttpsResult& result) {
            // Gone when the loader was destroyed meanwhile.
            if (const auto alive = weak.lock()) {
                on_page(alive, result);
            }
        });
    }

    void ListLoader::on_page(const std::shared_ptr<Run>& run, const https::HttpsResult& result) {
        const auto fail = [&](RestFailure<InstrumentLoadErrc> failure) {
            finish(run, std::unexpected(Failure{.errc = failure.errc, .detail = std::move(failure.detail), .list = run->list}));
        };
        const auto body = body_of<InstrumentLoadErrc>(result);
        if (!body) {
            return fail(body.error());
        }
        auto cursor = _venue.read(run->list, *body, run->summary);
        if (!cursor) {
            return fail(std::move(cursor.error()));
        }

        // The next page of this list, else the first of the next.
        run->cursor = std::move(*cursor);
        if (run->cursor.empty() && ++run->list == run->lists) {
            return finish(run, run->summary);
        }
        request(run);
    }

    void ListLoader::finish(const std::shared_ptr<Run>& run, std::expected<InstrumentLoadSummary, Failure> outcome) {
        // Done first, so that `done` may start another load.
        Done done = std::move(run->done);
        _run.reset();
        done(std::move(outcome));
    }
}
