#pragma once

#include <concepts>

namespace scoof::indicator {
    // A calculation over a sequence of inputs, updated one input at a time, with one current
    // value: an average, a band, a signal. Each declares what it takes, `Input`, and what it
    // gives, `Output`, which may be any value type: a double, a Price, a struct of several
    // values, or an optional event. Updates allocate nothing and read no clock, so the same
    // inputs give the same values, live or in a backtest.
    //
    // value() is meaningful once ready(): after enough inputs to fill the indicator's window.
    // reset() starts it over, as if new.
    //
    // An indicator produces a value per input, which its owner reads; something producing data
    // of its own, at times of its own, such as bars, is an aggregator instead.
    template<typename I>
    concept Indicator = requires(I& indicator, const I& view, const typename I::Input& input) {
        typename I::Input;
        typename I::Output;
        indicator.update(input);
        indicator.reset();
        { view.ready() } -> std::same_as<bool>;
        { view.value() } -> std::convertible_to<const typename I::Output&>;
    };
}
