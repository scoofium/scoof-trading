#include "scoof/strategy/AbsorptionFollow.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <string_view>

#include "engine/indicator/Inputs.h"
#include "engine/risk/RateLimit.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyValues.h"
#include "tools/decimal/DecimalText.h"
#include "tools/decimal/FixedCast.h"
#include "tools/str/WholeNumber.h"

namespace scoof::strategies {
    AbsorptionFollow::AbsorptionFollow(const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity qty, const AbsorptionTerms& terms):
        PositionHolder("absorption", context, reporter, instrument, qty),
        _terms(terms),
        _absorption(terms.window),
        _liquidations(terms.window) {}

    void AbsorptionFollow::on_start() {
        if (!size_up()) {
            return;
        }
        if (!subscribe<TradeTick>(instrument().value()) || !subscribe<QuoteTick>(instrument().value())) {
            reporter().error("could not subscribe to the trades and quotes of {}", instrument().value());
            return;
        }
        // Only when they decide anything: live, each is a subscription at the venue.
        if (_terms.liquidations != LiquidationRule::Ignore && !subscribe<Liquidation>(instrument().value())) {
            reporter().error("could not subscribe to the liquidations of {}", instrument().value());
            return;
        }
        reporter().info("trading {} of {} with whoever absorbs {:.1f} times what a level shows within {}, keeping {:.0f}% of it; held {} at most{}", qty(),
                        instrument().value(), _terms.ratio, std::chrono::duration_cast<std::chrono::seconds>(_terms.window), 100.0 * _terms.kept,
                        std::chrono::duration_cast<std::chrono::seconds>(_terms.hold),
                        _terms.liquidations == LiquidationRule::Require ? "; only where the flow absorbed began with liquidations"
                        : _terms.liquidations == LiquidationRule::Avoid ? "; only where the flow absorbed had no liquidations"
                                                                         : "");
    }

    void AbsorptionFollow::on_stop() {
        // Its timer goes with the strategy's others; the base closes the position.
        _timer.reset();
        _side = 0;
        _leaving = false;
        PositionHolder::on_stop();
    }

    void AbsorptionFollow::on_trade(const TradeTick& trade) {
        _absorption.update(indicator::input::flow(trade));
        _liquidations.expire(trade.ts_venue());
        act();
    }

    void AbsorptionFollow::on_quote(const QuoteTick& quote) {
        _absorption.update(indicator::input::flow(quote));
        _liquidations.expire(quote.ts_venue());
        act();
    }

    // Counted only: the flow they make comes as trades, which act() looks at.
    void AbsorptionFollow::on_liquidation(const Liquidation& liquidation) {
        _liquidations.update(liquidation);
    }

    bool AbsorptionFollow::absorbing(const indicator::AbsorptionSide& side) const noexcept {
        return side.absorbed > 0.0 && side.ratio() >= _terms.ratio && side.refilled >= _terms.kept * side.absorbed;
    }

    void AbsorptionFollow::act() {
        if (!_absorption.ready()) {
            return;
        }
        const indicator::AbsorptionValue& flow = _absorption.value();
        // For a dashboard: how much each side has taken of what it showed, whatever it does.
        publish_value("bid_ratio", flow.bid.ratio());
        publish_value("ask_ratio", flow.ask.ratio());
        // While its last order is under way it does nothing: it would trade the same move again.
        // on_orders_done() looks at the market again once it is done.
        if (waiting_for_orders()) {
            return;
        }
        if (_leaving) {
            return close();
        }
        if (_side > 0 && flow.bid.level < _level) {
            return leave("the bid it followed gave way");
        }
        if (_side < 0 && flow.ask.level > _level) {
            return leave("the ask it followed gave way");
        }
        if (_side != 0) {
            return;
        }
        // The side that took more of what it showed, if both absorb at once.
        const bool bid = absorbing(flow.bid) && _last_bid != flow.bid.level;
        const bool ask = absorbing(flow.ask) && _last_ask != flow.ask.level;
        if (bid && (!ask || flow.bid.ratio() >= flow.ask.ratio())) {
            if (allowed(1, flow.bid)) {
                enter(1, flow.bid);
            }
        } else if (ask && allowed(-1, flow.ask)) {
            enter(-1, flow.ask);
        }
    }

    bool AbsorptionFollow::allowed(const int side, const indicator::AbsorptionSide& at) {
        if (_terms.liquidations == LiquidationRule::Ignore) {
            return true;
        }
        const auto& liquidated = _liquidations.value();
        const std::size_t count = side > 0 ? liquidated.long_count : liquidated.short_count;
        if ((count > 0) == (_terms.liquidations == LiquidationRule::Require)) {
            return true;
        }
        // Left out as a level followed is: not looked at again while it stands.
        (side > 0 ? _last_bid : _last_ask) = at.level;
        const std::string_view positions = side > 0 ? "longs" : "shorts";
        reporter().info("{} {} absorbed {:.3f} into {:.3f} shown ({:.1f}x), not followed: {}", side > 0 ? "bid" : "ask", at.level, at.absorbed, at.shown, at.ratio(),
                        count > 0 ? std::format("{} {} liquidated within {}", count, positions, std::chrono::duration_cast<std::chrono::seconds>(_terms.window))
                                  : std::format("no {} liquidated within {}", positions, std::chrono::duration_cast<std::chrono::seconds>(_terms.window)));
        return false;
    }

    void AbsorptionFollow::enter(const int side, const indicator::AbsorptionSide& at) {
        const auto& liquidated = _liquidations.value();
        const std::size_t forced = side > 0 ? liquidated.long_count : liquidated.short_count;
        reporter().info("{} {} absorbed {:.3f} into {:.3f} shown ({:.1f}x), {:.0f}% kept{}", side > 0 ? "bid" : "ask", at.level, at.absorbed, at.shown, at.ratio(),
                        100.0 * at.refilled / at.absorbed,
                        _terms.liquidations == LiquidationRule::Ignore ? std::string()
                                                                         : std::format("; {} {} liquidated", forced, side > 0 ? "longs" : "shorts"));
        const Hold held = hold(side);
        // Tried once a level, whether or not the risk limits let the order go: a level that
        // cannot be traded now is not asked again with every tick. Not if an order of its own was
        // open, which act() waits out, so that it does not lose the level to it.
        if (held != Hold::waiting) {
            (side > 0 ? _last_bid : _last_ask) = at.level;
        }
        if (held != Hold::done) {
            return;
        }
        _side = side;
        _level = at.level;
        publish_value("side", side);
        publish_value("level", std::format("{}", at.level));
        _timer = this->at(now() + _terms.hold, [this] {
            _timer.reset();
            leave("held long enough");
        });
    }

    void AbsorptionFollow::leave(const std::string_view why) {
        reporter().info("leaving: {}", why);
        forget_timer();
        close();
    }

    void AbsorptionFollow::close() {
        // With an order of its own open, once it is done; refused by the limits, the next tick.
        _leaving = hold(0) != Hold::done;
        if (!_leaving) {
            _side = 0;
            publish_value("side", 0);
            publish_value("level", "");
        }
    }

    void AbsorptionFollow::on_orders_done() {
        act();
    }

    void AbsorptionFollow::forget_timer() {
        if (_timer) {
            // It fired, if it is not there to cancel.
            if (!cancel_timer(*_timer)) {
                reporter().detail("  the timer had fired already");
            }
            _timer.reset();
        }
    }

    namespace {
        using robot::OptionErrc;
        using robot::OptionError;
        using robot::StrategyNeeds;
        using robot::StrategyValues;
        using namespace std::chrono_literals;

        // What an AbsorptionFollow is made with, as its options say.
        struct Made final {
            InstrumentId instrument;
            Quantity qty;
            AbsorptionTerms terms;
        };

        // The value of the option `name`; empty if it is not among `values`, which resolved
        // values never leave it.
        std::string_view text_of(const StrategyValues& values, const std::string_view name) {
            const std::string* text = values.find(name);
            return text != nullptr ? std::string_view(*text) : std::string_view();
        }

        // A whole number of at least `least`, as seconds or a percentage are given.
        [[nodiscard]]
        std::expected<std::uint32_t, OptionError> number_of(const StrategyValues& values, const std::string_view name, const std::uint32_t least, const std::string_view what) {
            const std::string_view text = text_of(values, name);
            const auto number = whole_number<std::uint32_t>(text);
            if (!number || *number < least) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"{}\": {} is not {}", name, text, what)});
            }
            return *number;
        }

        [[nodiscard]]
        std::expected<Made, OptionError> made_of(const StrategyValues& values) {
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
            const std::string_view times = text_of(values, "ratio");
            const auto ratio = parse_decimal(times);
            if (!ratio || ratio->raw() <= 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"ratio\": {} is not how many times what a level shows, above zero", times)});
            }
            const auto window = number_of(values, "window", 1, "seconds of flow counted, at least 1");
            const auto hold = number_of(values, "hold", 1, "seconds a position is held, at least 1");
            const auto kept = number_of(values, "kept", 0, "a percentage, 0 to 100");
            if (!window || !hold || !kept) {
                return std::unexpected(!window ? window.error() : !hold ? hold.error() : kept.error());
            }
            if (*kept > 100) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"kept\": {} is not a percentage, 0 to 100", *kept)});
            }
            const std::string_view rule = text_of(values, "liquidations");
            const auto liquidations = parse_liquidation_rule(rule);
            if (!liquidations) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"liquidations\": {} is not ignore, require or avoid", rule)});
            }
            double times_shown = static_cast<double>(ratio->raw());
            for (auto digits = ratio->precision(); digits > 0; --digits) {
                times_shown /= 10.0;
            }
            return Made{
                .instrument = *instrument,
                .qty = *qty,
                .terms = {.window = std::chrono::seconds(*window),
                          .ratio = times_shown,
                          .kept = *kept / 100.0,
                          .hold = std::chrono::seconds(*hold),
                          .liquidations = *liquidations},
            };
        }
    }

    StrategyFactory absorption_follow_factory() {
        return StrategyFactory{
            .name = "absorption",
            .about = "goes long when the best bid absorbs selling, and short when the best ask absorbs buying, with market orders; needs quotes of the book's top",
            .params = {{.name = "instrument", .fallback = "", .help = "the instrument traded, an engine instrument id", .instrument = true},
                       {.name = "qty", .fallback = "0.001", .help = "the position held, long or short"},
                       {.name = "window", .fallback = "10", .help = "seconds of flow counted"},
                       {.name = "ratio", .fallback = "3", .help = "times what a level showed it must take to be followed"},
                       {.name = "kept", .fallback = "50", .help = "percent of that the level must not have lost"},
                       {.name = "hold", .fallback = "60", .help = "seconds a position is held, unless its level gives way first"},
                       {.name = "liquidations", .fallback = "ignore",
                        .help = "ignore, or follow a level only where the venue pushed liquidations of the side it absorbed within the window (require), or none (avoid)"}},
            .needs = [](const StrategyValues& values) -> std::expected<StrategyNeeds, OptionError> {
                const auto made = made_of(values);
                if (!made) {
                    return std::unexpected(made.error());
                }
                // Held to its size: it is in one position at a time, entered and left whole.
                return StrategyNeeds{
                    .instruments = {made->instrument},
                    .risk = {.limits = {.max_order_quantity = made->qty, .max_position_quantity = made->qty, .max_open_orders = 2}, .submit_rate = RateLimit{.count = 30, .interval = 1min}},
                    .venue_bars = false,
                };
            },
            .make = [](const RobotContext context, const StrategyValues& values, Reporter& reporter) -> std::unique_ptr<RobotStrategy> {
                // needs() let the values pass, so a strategy is made of them; were they not,
                // there is none to make.
                const auto made = made_of(values);
                if (!made) {
                    reporter.error("absorption: {}", made.error().detail);
                    return nullptr;
                }
                return std::make_unique<AbsorptionFollow>(context, reporter, made->instrument, made->qty, made->terms);
            },
        };
    }
}
