#pragma once

#include <concepts>
#include <functional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

#include "engine/indicator/Indicator.h"

namespace scoof::indicator {
    // The bus priority bindings subscribe at: above the default 0 of a strategy's handlers, so
    // that an indicator has taken a bar before its strategy sees the bar.
    inline constexpr int INDICATOR_PRIORITY = 100;

    // Whether `Project` turns a `T` into an input of `I`.
    template<typename T, typename I, typename Project>
    concept Feeds = Indicator<I> && std::invocable<const Project&, const T&> && std::convertible_to<std::invoke_result_t<const Project&, const T&>, typename I::Input>;

    // Keeps `I` up to date from the messages of type T on a topic of `Bus`, such as a
    // DataEngine's "data.bars.<bar type>": each goes through `Project`, e.g. input::close, into
    // the indicator, ahead of the subscribers of a lower priority. Owns the indicator, which its
    // owner reads; ends its subscription when destroyed. Make one with bind_indicator().
    //
    // The indicator's value goes on no bus: a bus carries only the types it was made with, and
    // an indicator's Output may be any.
    template<typename Bus, typename T, typename I, typename Project>
        requires Feeds<T, I, Project>
    class IndicatorBinding final {
    public:
        IndicatorBinding(Bus& bus, const std::string_view topic, I indicator, Project project, const int priority = INDICATOR_PRIORITY):
            _indicator(std::move(indicator)),
            _project(std::move(project)),
            _subscription(bus.template subscribe<T>(topic, [this](const T& item) { update(item); }, priority)) {}

        // The subscription calls back into this.
        IndicatorBinding(const IndicatorBinding&) = delete;
        IndicatorBinding& operator=(const IndicatorBinding&) = delete;

        // Feeds `history`, oldest first: what came before the subscription, such as the bars a
        // DataEngine request returned, so that the indicator is ready sooner.
        void warm_up(const std::span<const T> history) {
            for (const T& item: history) {
                update(item);
            }
        }

        [[nodiscard]]
        const I& indicator() const noexcept {
            return _indicator;
        }

        [[nodiscard]]
        I& indicator() noexcept {
            return _indicator;
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _indicator.ready();
        }

        [[nodiscard]]
        const typename I::Output& value() const noexcept {
            return _indicator.value();
        }

    private:
        void update(const T& item) {
            _indicator.update(std::invoke(_project, item));
        }

        I _indicator;
        Project _project;
        typename Bus::Subscription _subscription; // last: ends before what it calls is gone
    };

    // An IndicatorBinding of `indicator`, fed the T of `topic` on `bus` through `project`.
    template<typename T, typename Bus, typename I, typename Project>
        requires Feeds<T, I, Project>
    [[nodiscard]]
    IndicatorBinding<Bus, T, I, Project> bind_indicator(Bus& bus, const std::string_view topic, I indicator, Project project, const int priority = INDICATOR_PRIORITY) {
        return IndicatorBinding<Bus, T, I, Project>(bus, topic, std::move(indicator), std::move(project), priority);
    }
}
