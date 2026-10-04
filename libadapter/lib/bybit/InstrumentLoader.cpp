#include "InstrumentLoader.h"

#include <cassert>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "bybit/Endpoints.h"
#include "bybit/details/InstrumentConverter.h"
#include "bybit/parser/RestParser.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    struct InstrumentLoader::Run final {
        InstrumentLoader* loader = nullptr;
        std::vector<api::Category> categories{};
        std::size_t index = 0; // the category being loaded
        std::string cursor{};  // of its next page; empty for the first
        InstrumentLoadSummary summary{};
        Done done{};
        api::RestParser parser{};

        [[nodiscard]]
        api::Category category() const noexcept {
            return categories[index];
        }
    };

    InstrumentLoader::InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies):
        _fetch(std::move(fetch)),
        _instruments(instruments),
        _currencies(currencies) {}

    InstrumentLoader::~InstrumentLoader() = default;

    void InstrumentLoader::load(const std::span<const api::Category> categories, Done done) {
        assert(!loading() && "a load started while another runs");
        _run = std::make_shared<Run>(Run{.loader = this, .categories = {categories.begin(), categories.end()}, .done = std::move(done)});
        if (categories.empty()) {
            return finish(_run, InstrumentLoadSummary{});
        }
        request(_run);
    }

    void InstrumentLoader::request(const std::shared_ptr<Run>& run) {
        const std::weak_ptr<Run> weak = run;
        run->loader->_fetch(api::instruments_info_target(run->category(), run->cursor), [weak](https::HttpsResult result) {
            // Gone when the loader was destroyed meanwhile.
            if (const auto alive = weak.lock()) {
                on_page(alive, std::move(result));
            }
        });
    }

    void InstrumentLoader::on_page(const std::shared_ptr<Run>& run, https::HttpsResult result) {
        const auto fail = [&](const InstrumentLoadErrc errc, std::string detail) {
            finish(run, std::unexpected(InstrumentLoadError{.errc = errc, .category = run->category(), .detail = std::move(detail)}));
        };
        if (!result) {
            return fail(InstrumentLoadErrc::request_failed, std::format("{} ({})", result.error().error.message(), result.error().cause.message()));
        }
        if (result->status != 200) {
            return fail(InstrumentLoadErrc::http_error, std::format("HTTP {}: {}", result->status, std::string_view(result->body).substr(0, 200)));
        }
        auto page = run->parser.instruments(result->body);
        if (!page) {
            return fail(InstrumentLoadErrc::invalid_response, std::format("{} at '{}'", to_string(page.error().errc), page.error().field));
        }
        if (!page->ok()) {
            return fail(InstrumentLoadErrc::rejected, std::format("retCode {}: {}", page->ret_code, page->ret_msg));
        }

        Instruments& instruments = run->loader->_instruments;
        Currencies& currencies = run->loader->_currencies;
        for (const api::InstrumentInfo& info: page->result.instruments) {
            bool known = true;
            for (const std::string_view symbol: details::currency_symbols(info)) {
                if (symbol.empty() || currencies.find(symbol) != nullptr) {
                    continue;
                }
                if (const auto currency = Currency::from(details::DEFAULT_CURRENCY_PRECISION, symbol)) {
                    currencies.add(*currency);
                } else {
                    known = false; // a symbol too long for a Currency
                }
            }
            auto instrument = known ? details::to_instrument(run->category(), info, currencies) : std::unexpected(details::SkipReason::invalid);
            if (instrument) {
                instruments.add(std::move(*instrument));
                ++run->summary.loaded;
            } else {
                ++run->summary.skipped;
            }
        }

        // The next page of this category, else the first of the next.
        run->cursor = std::move(page->result.next_page_cursor);
        if (run->cursor.empty() && ++run->index == run->categories.size()) {
            return finish(run, run->summary);
        }
        request(run);
    }

    void InstrumentLoader::finish(const std::shared_ptr<Run>& run, std::expected<InstrumentLoadSummary, InstrumentLoadError> outcome) {
        // Done first, so that `done` may start another load.
        Done done = std::move(run->done);
        run->loader->_run.reset();
        done(std::move(outcome));
    }
}
