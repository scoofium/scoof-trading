#include "scoof/strategy/AbsorptionFollow.h"

#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <variant>

#include "engine/indicator/Inputs.h"
#include "engine/risk/RateLimit.h"
#include "model/order/OrderSide.h"
#include "model/order/TimeInForce.h"
#include "protocol/common/DecimalText.h"
#include "robot/setup/OptionError.h"
#include "robot/setup/WholeNumber.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::strategies {
    AbsorptionFollow::AbsorptionFollow(const RobotContext context, Reporter& reporter, const InstrumentId instrument, const Quantity<> qty, const AbsorptionTerms& terms):
        PositionHolder("absorption", context, reporter, instrument, qty),
        _terms(terms),
        _absorption(terms.window) {}

    void AbsorptionFollow::on_start() {
        if (!size_up()) {
            return;
        }
        if (!subscribe<TradeTick>(instrument().value()) || !subscribe<QuoteTick>(instrument().value())) {
            reporter().error("could not subscribe to the trades and quotes of {}", instrument().value());
            return;
        }
        reporter().info("trading {} of {} with whoever absorbs {:.1f} times what a level shows within {}, keeping {:.0f}% of it; held {} at most", qty(),
                        instrument().value(), _terms.ratio, std::chrono::duration_cast<std::chrono::seconds>(_terms.window), 100.0 * _terms.kept,
                        std::chrono::duration_cast<std::chrono::seconds>(_terms.hold));
        reporter().info("entering by joining the level, an order waiting {} at most", std::chrono::duration_cast<std::chrono::seconds>(_terms.wait));
        if (_terms.exit_wait.count() > 0) {
            reporter().info("leaving by an order at the other side's best, waiting {} at most before the market", std::chrono::duration_cast<std::chrono::seconds>(_terms.exit_wait));
        } else {
            reporter().info("leaving with a market order");
        }
    }

    void AbsorptionFollow::on_stop() {
        // Its timer goes with the strategy's others; the base closes the position.
        _timer.reset();
        _stage = Stage::Out;
        PositionHolder::on_stop();
    }

    void AbsorptionFollow::on_trade(const TradeTick& trade) {
        _absorption.update(indicator::input::flow(trade));
        act();
    }

    void AbsorptionFollow::on_quote(const QuoteTick& quote) {
        _absorption.update(indicator::input::flow(quote));
        act();
    }

    bool AbsorptionFollow::absorbing(const indicator::AbsorptionSide& side) const noexcept {
        return side.absorbed > 0.0 && side.ratio() >= _terms.ratio && side.refilled >= _terms.kept * side.absorbed;
    }

    void AbsorptionFollow::act() {
        if (!_absorption.ready()) {
            return;
        }
        const indicator::AbsorptionValue& flow = _absorption.value();
        const bool gave_way = _side > 0 ? flow.bid.level < _level : flow.ask.level > _level;
        switch (_stage) {
            case Stage::Out: {
                // The side that took more of what it showed, if both absorb at once.
                const bool bid = absorbing(flow.bid) && _last_bid != flow.bid.level;
                const bool ask = absorbing(flow.ask) && _last_ask != flow.ask.level;
                if (bid && (!ask || flow.bid.ratio() >= flow.ask.ratio())) {
                    join(1, flow.bid);
                } else if (ask) {
                    join(-1, flow.ask);
                }
                return;
            }
            case Stage::In:
                if (gave_way) {
                    leave(_side > 0 ? "the bid it followed gave way" : "the ask it followed gave way");
                }
                return;
            case Stage::Joining:
            case Stage::Leaving:
                return; // its order rests: filled, or out of time, it tells
            case Stage::Closing:
                return close(); // the market order that could not go before
        }
    }

    void AbsorptionFollow::move_to(const Stage stage) {
        if (_timer) {
            // It fired, if it is not there to cancel.
            if (!cancel_timer(*_timer)) {
                reporter().detail("  the timer had fired already");
            }
            _timer.reset();
        }
        _stage = stage;
    }

    void AbsorptionFollow::join(const int side, const indicator::AbsorptionSide& at) {
        reporter().info("{} {} absorbed {:.3f} into {:.3f} shown ({:.1f}x), {:.0f}% kept", side > 0 ? "bid" : "ask", at.level, at.absorbed, at.shown, at.ratio(),
                        100.0 * at.refilled / at.absorbed);
        // Tried once a level, whether or not the order went: a level that cannot be traded now
        // is not asked again with every tick.
        (side > 0 ? _last_bid : _last_ask) = at.level;
        if (!open_orders().empty()) {
            reporter().info("  an order is still open; not joining");
            return;
        }
        // Before the order goes: what becomes of it may be told from inside the call.
        move_to(Stage::Joining);
        _side = side;
        _level = at.level;
        reporter().info("  joining the {} at {} with {}", side > 0 ? "bid" : "ask", at.level, qty());
        const auto placed = limit(instrument(), side > 0 ? OrderSide::Buy : OrderSide::Sell, qty(), at.level, TimeInForce::GoodTillCancel, true);
        if (!placed) {
            reporter().error("  the order was not submitted: execution engine error {}", static_cast<int>(placed.error()));
            return move_to(Stage::Out);
        }
        if (_stage == Stage::Joining) {
            _timer = at_time(_terms.wait, [this] { take_back("not entering: not filled in time"); });
        }
    }

    void AbsorptionFollow::leave(const std::string_view why) {
        reporter().info("leaving: {}", why);
        if (_terms.exit_wait.count() > 0) {
            // Before the order goes, as when joining.
            move_to(Stage::Leaving);
            const indicator::AbsorptionValue& flow = _absorption.value();
            if (rest_out(_side > 0 ? flow.ask.level : flow.bid.level)) {
                if (_stage == Stage::Leaving) {
                    _timer = at_time(_terms.exit_wait, [this] { take_back("  not out in time: leaving at the market"); });
                }
                return;
            }
        }
        close();
    }

    void AbsorptionFollow::close() {
        move_to(Stage::Closing);
        // Refused, with an order of its own still open or by the limits, the next tick tries again.
        if (hold(0)) {
            move_to(Stage::Out);
        }
    }

    void AbsorptionFollow::take_back(const std::string_view why) {
        reporter().info("{}", why);
        // Its cancelling tells what is next; with nothing to cancel, the order is gone already.
        if (cancel_all(instrument()) == 0) {
            ended();
        }
    }

    void AbsorptionFollow::ended() {
        if (_stage == Stage::Joining) {
            move_to(Stage::Out);
        } else if (_stage == Stage::Leaving) {
            close(); // the market takes out what the order left
        }
    }

    void AbsorptionFollow::on_order_event(const Order& order, const OrderEvent& event) {
        PositionHolder::on_order_event(order, event);
        const bool filled = std::holds_alternative<OrderFilled>(event);
        const bool gone = std::holds_alternative<OrderRejected>(event) || std::holds_alternative<OrderCanceled>(event) || std::holds_alternative<OrderExpired>(event);
        // The entry opens a position, the orders out only reduce one: that tells them apart
        // when one is still told of while the other rests.
        if (_stage == Stage::Joining && !order.reduce_only()) {
            if (filled) {
                // One fill is the position, held `hold` at most: what the order has left is not waited for.
                move_to(Stage::In);
                _timer = at_time(_terms.hold, [this] { leave("held long enough"); });
                if (order.is_open() && !cancel(order.client_order_id())) {
                    reporter().error("  what is left of the entry order could not be withdrawn");
                }
            } else if (gone) {
                ended();
            }
        } else if (_stage == Stage::Leaving && order.reduce_only()) {
            if (filled && !order.is_open()) {
                move_to(Stage::Out); // all of it: a part leaves the rest waiting on
            } else if (gone) {
                ended();
            }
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
            Quantity<> qty;
            AbsorptionTerms terms;
        };

        // The value of the option `name`; empty if it is not among `values`, which resolved
        // values never leave it.
        std::string_view text_of(const StrategyValues& values, const std::string_view name) {
            const std::string* text = values.find(name);
            return text != nullptr ? std::string_view(*text) : std::string_view();
        }

        // A whole number of at least `least`, as seconds or a percentage are given.
        std::expected<std::uint32_t, OptionError> number_of(const StrategyValues& values, const std::string_view name, const std::uint32_t least, const std::string_view what) {
            const std::string_view text = text_of(values, name);
            const auto number = robot::whole_number<std::uint32_t>(text);
            if (!number || *number < least) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"{}\": {} is not {}", name, text, what)});
            }
            return *number;
        }

        std::expected<Made, OptionError> made_of(const StrategyValues& values) {
            const std::string_view id = text_of(values, "instrument");
            const auto instrument = InstrumentId::from(id);
            if (!instrument) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, id.empty() ? std::string("\"instrument\": which instrument to trade") : std::format("{} is no instrument id", id)});
            }
            const std::string_view size = text_of(values, "qty");
            const auto qty = protocol::parse_decimal(size);
            if (!qty || qty->raw() <= 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} is no quantity", size)});
            }
            const std::string_view times = text_of(values, "ratio");
            const auto ratio = protocol::parse_decimal(times);
            if (!ratio || ratio->raw() <= 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"ratio\": {} is not how many times what a level shows, above zero", times)});
            }
            const auto window = number_of(values, "window", 1, "seconds of flow counted, at least 1");
            const auto hold = number_of(values, "hold", 1, "seconds a position is held, at least 1");
            const auto kept = number_of(values, "kept", 0, "a percentage, 0 to 100");
            const auto wait = number_of(values, "wait", 1, "seconds an entry order waits, at least 1");
            const auto exit_wait = number_of(values, "exit-wait", 0, "seconds the order that takes it out waits, or 0 for a market order");
            if (!window || !hold || !kept || !wait || !exit_wait) {
                return std::unexpected(!window ? window.error() : !hold ? hold.error() : !kept ? kept.error() : !wait ? wait.error() : exit_wait.error());
            }
            if (*kept > 100) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("\"kept\": {} is not a percentage, 0 to 100", *kept)});
            }
            double times_shown = static_cast<double>(ratio->raw());
            for (auto digits = ratio->precision(); digits > 0; --digits) {
                times_shown /= 10.0;
            }
            return Made{
                .instrument = *instrument,
                .qty = Quantity<>(static_cast<FixedValue>(qty->raw()), qty->precision()),
                .terms = {.window = std::chrono::seconds(*window),
                          .ratio = times_shown,
                          .kept = *kept / 100.0,
                          .hold = std::chrono::seconds(*hold),
                          .wait = std::chrono::seconds(*wait),
                          .exit_wait = std::chrono::seconds(*exit_wait)},
            };
        }
    }

    StrategyFactory absorption_follow_factory() {
        return StrategyFactory{
            .name = "absorption",
            .about = "joins the best bid when it absorbs selling, to go long, and the best ask when it absorbs buying, to go short, and leaves by an order at the other side; needs quotes of the book's top",
            .params = {{.name = "instrument", .fallback = "", .help = "the instrument traded, an engine instrument id", .instrument = true},
                       {.name = "qty", .fallback = "0.001", .help = "the position held, long or short"},
                       {.name = "window", .fallback = "10", .help = "seconds of flow counted"},
                       {.name = "ratio", .fallback = "3", .help = "times what a level showed it must take to be followed"},
                       {.name = "kept", .fallback = "50", .help = "percent of that the level must not have lost"},
                       {.name = "hold", .fallback = "60", .help = "seconds a position is held, unless its level gives way first"},
                       {.name = "wait", .fallback = "10", .help = "seconds its entry order waits at the level to be filled"},
                       {.name = "exit-wait", .fallback = "5", .help = "seconds the order that takes it out waits at the other side's best before a market order does; 0 for that at once"}},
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
