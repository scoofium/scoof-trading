#include "adapter/okx/execution/ExecutionTracker.h"

#include "adapter/common/details/AccountBalances.h"
#include "adapter/common/details/Decimals.h"
#include "adapter/okx/details/ExecutionConverter.h"
#include "adapter/okx/instrument/Symbology.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    ExecutionTracker::ExecutionTracker(const Instruments& instruments, const Currencies& currencies, const ContractSizes& sizes):
        ExecutionTrackerBase(instruments),
        _currencies(currencies),
        _sizes(sizes) {}

    std::vector<OrderEvent> ExecutionTracker::on_order(const api::Order& update, const std::chrono::milliseconds ts_local) {
        ++_stats.orders;
        std::vector<OrderEvent> applied;
        const Instrument* found = instrument(instrument_id(update.inst_id));
        const auto id = details::client_order_id(update);
        const auto venue_id = VenueOrderId::from(update.ord_id);
        if (found == nullptr || !id || !venue_id) {
            ++_stats.skipped;
            return applied;
        }
        const InstrumentSpec& spec = spec_of(*found);
        Tracked* tracked = find_or_adopt(*id, spec, details::to_order_params(spec, _sizes, update), update.created_time);
        if (tracked == nullptr) {
            return applied;
        }
        const Order& order = tracked->order;
        const auto ts = update.updated_time;

        // OKX has it, so it was sent, and accepted: "orders" sends no rejections.
        if (order.status() == OrderStatus::Initialized) {
            apply(*tracked, OrderSubmitted{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }
        if (!order.venue_order_id()) {
            apply(*tracked, OrderAccepted{.client_order_id = *id, .venue_order_id = *venue_id, .ts_venue = ts, .ts_local = ts_local}, applied);
        }

        // Amended. OKX sizes a spot market buy in the quote currency, so its size says nothing here.
        const auto size = details::sized_in_quote(update) ? std::nullopt : _sizes.quantity(spec, update.inst_id, update.size);
        const auto price = update.price ? adapter::details::price(spec, *update.price) : std::nullopt;
        amend(*tracked, size, price, std::nullopt, ts, ts_local, applied);

        if (auto fill = details::to_fill(*found, _sizes, _currencies, update, ts_local)) {
            ++_stats.executions;
            const auto result = this->fill(tracked, spec, *fill);
            if (!result && result.error() == OrderError::DuplicateFill) {
                return applied;
            }
            if (result) {
                applied.push_back(*fill);
            }
        } else if (fill.error() != details::ExecutionSkip::no_fill) {
            ++_stats.skipped;
        }

        if (update.state == api::OrderState::Canceled || update.state == api::OrderState::MmpCanceled) {
            close(*tracked, OrderCanceled{.client_order_id = *id, .ts_venue = ts, .ts_local = ts_local}, std::nullopt, applied);
        }
        return applied;
    }

    std::optional<FundingPayment> ExecutionTracker::on_funding(const api::Bill& bill, const std::chrono::milliseconds ts_local) {
        const Instrument* found = instrument(instrument_id(bill.inst_id));
        if (found == nullptr) {
            ++_stats.skipped;
            return std::nullopt;
        }
        auto payment = details::to_funding_payment(*found, _currencies, bill, ts_local);
        if (!payment) {
            ++_stats.skipped;
            return std::nullopt;
        }
        if (!apply_funding(*payment)) {
            return std::nullopt;
        }
        return *payment;
    }

    std::optional<PositionSnapshot> ExecutionTracker::on_position(const api::Position& update, const std::chrono::milliseconds ts_local) {
        return position_update(instrument(instrument_id(update.inst_id)),
                               [&](const InstrumentSpec& spec) { return details::to_position_snapshot(spec, _sizes, update, ts_local); });
    }

    std::vector<AccountBalance> ExecutionTracker::on_account(const api::Account& account) const {
        std::vector<AccountBalance> out;
        for (const api::Balance& balance: account.details) {
            if (const auto converted = adapter::details::to_balance(_currencies, balance.ccy, balance.cash_balance, balance.frozen_balance)) {
                out.push_back(*converted);
            }
        }
        return out;
    }
}
