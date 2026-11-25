#include "scoof/strategy/EmaCross.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "engine/indicator/Inputs.h"
#include "engine/risk/RateLimit.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyValues.h"
#include "tools/decimal/DecimalText.h"
#include "tools/decimal/FixedCast.h"
#include "tools/str/WholeNumber.h"

namespace scoof::strategies {
    namespace {
        std::string timestamp(const std::chrono::milliseconds time) {
            return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
        }
    }

    EmaCross::EmaCross(const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity qty, const std::string_view bars,
                       const std::size_t fast, const std::size_t slow, const AggregationSource source):
        PositionHolder("emacross", context, reporter, instrument, qty),
        _bar_type(std::format("{}-{}-LAST-{}", instrument.value(), bars, to_string(source))),
        _fast_period(fast),
        _slow_period(slow) {}

    void EmaCross::on_start() {
        if (!size_up()) {
            return;
        }

        // Quotes for the risk engine to value the orders by, and the bars.
        if (!subscribe<QuoteTick>(instrument().value()) || !subscribe<Bar>(_bar_type)) {
            reporter().error("could not subscribe to {}", _bar_type);
            return;
        }
        _fast = bind<Bar>(_bar_type, indicator::Ema(_fast_period), indicator::input::close);
        _slow = bind<Bar>(_bar_type, indicator::Ema(_slow_period), indicator::input::close);
        const bool asked = request<Bar>(_bar_type, {.limit = 3 * _slow_period}, [this](const std::span<const Bar> history) {
            for (const Bar& bar: history) {
                _fast->update(indicator::input::close(bar));
                _slow->update(indicator::input::close(bar));
            }
            reporter().info("warmed up from {} bars: fast {:.2f}, slow {:.2f}", history.size(), _fast->value(), _slow->value());
        });
        if (!asked) {
            reporter().error("could not ask for the history of {}; warming up from live bars", _bar_type);
        }
        reporter().info("trading {} of {} on {} bars, EMA {} against {}", qty(), instrument().value(), _bar_type, _fast_period, _slow_period);
    }

    void EmaCross::on_bar(const Bar& bar) {
        if (_fast == nullptr || !_fast->ready() || !_slow->ready()) {
            return;
        }
        const bool above = _fast->value() > _slow->value();
        reporter().detail("{} close {}  fast {:.2f}  slow {:.2f}", timestamp(bar.ts_venue().since_epoch()), bar.close(), _fast->value(), _slow->value());
        // For a dashboard: the averages, and which side they want.
        publish_value("fast", _fast->value());
        publish_value("slow", _slow->value());
        publish_value("above", above);
        const bool crossed = _above.has_value() && *_above != above;
        const bool first = !_above.has_value();
        _above = above;
        if (!crossed && !first) {
            return;
        }
        // One that cannot be traded while an order is open is once it is done; one the risk
        // limits refuse waits for the next cross.
        switch (hold(above ? 1 : -1)) {
            case Hold::done:
                break;
            case Hold::waiting:
                reporter().detail("  the cross is traded once the open order is done");
                break;
            case Hold::refused:
                reporter().detail("  the cross is not traded");
                break;
        }
    }

    void EmaCross::on_orders_done() {
        // The side of the last cross, which a later one may have changed meanwhile.
        if (_above && hold(*_above ? 1 : -1) == Hold::refused) {
            reporter().detail("  the cross is not traded");
        }
    }

    namespace {
        using robot::OptionErrc;
        using robot::OptionError;
        using robot::StrategyNeeds;
        using robot::StrategyValues;
        using namespace std::chrono_literals;

        // What an EmaCross is made with, as its options say.
        struct Terms final {
            InstrumentId instrument;
            Quantity qty;
            std::string bars;
            AggregationSource source = AggregationSource::Internal;
            std::size_t fast = 0;
            std::size_t slow = 0;
        };

        // The value of the option `name`; empty if it is not among `values`, which resolved
        // values never leave it.
        std::string_view text_of(const StrategyValues& values, const std::string_view name) {
            const std::string* text = values.find(name);
            return text != nullptr ? std::string_view(*text) : std::string_view();
        }

        // A period of bars: a whole number above zero.
        [[nodiscard]]
        std::expected<std::size_t, OptionError> period_of(const StrategyValues& values, const std::string_view name) {
            const std::string_view text = text_of(values, name);
            const auto period = whole_number<std::size_t>(text);
            if (!period || *period == 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"{}\": {} is no period of bars", name, text)});
            }
            return *period;
        }

        // The terms `values` give; why not, for what is no instrument id, no quantity above
        // zero, no period, or a slow period no longer than the fast.
        [[nodiscard]]
        std::expected<Terms, OptionError> terms_of(const StrategyValues& values) {
            const std::string_view id = text_of(values, "instrument");
            const auto instrument = InstrumentId::from(id);
            if (!instrument) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, id.empty() ? std::string("\"instrument\": which instrument to trade") : std::format("{} is no instrument id", id)});
            }
            const std::string_view size = text_of(values, "qty");
            const auto parsed = parse_decimal(size);
            const auto qty = parsed ? checked_fixed_cast<Quantity>(*parsed) : std::nullopt;
            if (!qty || qty->raw() == 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} is no quantity", size)});
            }
            const auto fast = period_of(values, "fast");
            const auto slow = period_of(values, "slow");
            if (!fast || !slow) {
                return std::unexpected(fast ? slow.error() : fast.error());
            }
            if (*slow <= *fast) {
                return std::unexpected(OptionError{OptionErrc::conflict, std::format("the slow period, {}, must be longer than the fast one, {}", *slow, *fast)});
            }
            return Terms{
                .instrument = *instrument,
                .qty = *qty,
                .bars = std::string(text_of(values, "bars")),
                .source = text_of(values, "venue-bars") == "true" ? AggregationSource::External : AggregationSource::Internal,
                .fast = *fast,
                .slow = *slow,
            };
        }
    }

    StrategyFactory ema_cross_factory() {
        return StrategyFactory{
            .name = "emacross",
            .about = "long while a fast EMA of the bars' closes is above a slow one, short while below",
            .params = {{.name = "instrument", .fallback = "", .help = "the instrument traded, an engine instrument id", .instrument = true},
                       {.name = "qty", .fallback = "0.001", .help = "the position held, long or short"},
                       {.name = "bars", .fallback = "1-MINUTE", .help = "the bars the averages are of, without their price type"},
                       {.name = "venue-bars", .fallback = "false", .help = "the venue's own bars, with history to warm up from, not those built from the trades", .flag = true},
                       {.name = "fast", .fallback = "9", .help = "the fast average's period, in bars"},
                       {.name = "slow", .fallback = "21", .help = "the slow average's period, in bars, longer than the fast"}},
            .needs = [](const StrategyValues& values) -> std::expected<StrategyNeeds, OptionError> {
                const auto terms = terms_of(values);
                if (!terms) {
                    return std::unexpected(terms.error());
                }
                // Held to its size: an order flips the position at most, and a few a minute.
                return StrategyNeeds{
                    .instruments = {terms->instrument},
                    .risk = {.limits = {.max_order_quantity = terms->qty * 2, .max_position_quantity = terms->qty,
                                        .max_open_orders = 2},
                             .submit_rate = RateLimit{.count = 10, .interval = 1min}},
                    .venue_bars = terms->source == AggregationSource::External,
                };
            },
            .make = [](const RobotContext context, const StrategyValues& values, Reporter& reporter) -> std::unique_ptr<RobotStrategy> {
                // needs() let the values pass, so they are terms; were they not, there is no
                // strategy to make of them.
                const auto terms = terms_of(values);
                if (!terms) {
                    reporter.error("emacross: {}", terms.error().detail);
                    return nullptr;
                }
                return std::make_unique<EmaCross>(context, reporter, terms->instrument, terms->qty, terms->bars, terms->fast, terms->slow, terms->source);
            },
        };
    }
}
