#include "InstrumentLoader.h"

#include <cassert>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "okx/Endpoints.h"
#include "okx/details/InstrumentConverter.h"
#include "okx/parser/RestParser.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    struct InstrumentLoader::Run final {
        InstrumentLoader* loader = nullptr;
        std::vector<api::InstType> types{};
        std::size_t index = 0; // the type being loaded
        InstrumentLoadSummary summary{};
        Done done{};
        api::RestParser parser{};

        [[nodiscard]]
        api::InstType type() const noexcept {
            return types[index];
        }
    };

    InstrumentLoader::InstrumentLoader(RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes):
        _fetch(std::move(fetch)),
        _instruments(instruments),
        _currencies(currencies),
        _contract_sizes(contract_sizes) {}

    InstrumentLoader::~InstrumentLoader() = default;

    void InstrumentLoader::load(const std::span<const api::InstType> types, Done done) {
        assert(!loading() && "a load started while another runs");
        _run = std::make_shared<Run>(Run{.loader = this, .types = {types.begin(), types.end()}, .done = std::move(done)});
        if (types.empty()) {
            return finish(_run, InstrumentLoadSummary{});
        }
        request(_run);
    }

    void InstrumentLoader::request(const std::shared_ptr<Run>& run) {
        const std::weak_ptr<Run> weak = run;
        run->loader->_fetch(api::instruments_target(run->type()), [weak](https::HttpsResult result) {
            // Gone when the loader was destroyed meanwhile.
            if (const auto alive = weak.lock()) {
                on_list(alive, std::move(result));
            }
        });
    }

    void InstrumentLoader::on_list(const std::shared_ptr<Run>& run, https::HttpsResult result) {
        const auto fail = [&](const InstrumentLoadErrc errc, std::string detail) {
            finish(run, std::unexpected(InstrumentLoadError{.errc = errc, .inst_type = run->type(), .detail = std::move(detail)}));
        };
        if (!result) {
            return fail(InstrumentLoadErrc::request_failed, std::format("{} ({})", result.error().error.message(), result.error().cause.message()));
        }
        if (result->status != 200) {
            return fail(InstrumentLoadErrc::http_error, std::format("HTTP {}: {}", result->status, std::string_view(result->body).substr(0, 200)));
        }
        auto list = run->parser.instruments(result->body);
        if (!list) {
            return fail(InstrumentLoadErrc::invalid_response, std::format("{} at '{}'", to_string(list.error().errc), list.error().field));
        }
        if (!list->ok()) {
            return fail(InstrumentLoadErrc::rejected, std::format("code {}: {}", list->code, list->msg));
        }

        InstrumentLoader& loader = *run->loader;
        for (const api::InstrumentInfo& info: list->data) {
            bool known = true;
            for (const std::string_view symbol: details::currency_symbols(info)) {
                if (symbol.empty() || loader._currencies.find(symbol) != nullptr) {
                    continue;
                }
                if (const auto currency = Currency::from(details::DEFAULT_CURRENCY_PRECISION, symbol)) {
                    loader._currencies.add(*currency);
                } else {
                    known = false; // a symbol too long for a Currency
                }
            }
            auto instrument = known ? details::to_instrument(info, loader._currencies) : std::unexpected(details::SkipReason::invalid);
            if (!instrument) {
                ++run->summary.skipped;
                continue;
            }
            // Before the instrument, so that nothing finds one without the other.
            if (const auto per_contract = details::base_per_contract(info)) {
                loader._contract_sizes.set(info.inst_id, *per_contract);
            } else {
                loader._contract_sizes.erase(info.inst_id);
            }
            loader._instruments.add(std::move(*instrument));
            ++run->summary.loaded;
        }

        if (++run->index == run->types.size()) {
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
