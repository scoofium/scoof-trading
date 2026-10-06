#pragma once

#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

#include "indicator/Indicator.h"

namespace scoof::indicator {
    // Passes a value on as it is.
    struct Identity final {
        template<typename T>
        constexpr const T& operator()(const T& value) const noexcept {
            return value;
        }
    };

    // Whether `Project` turns `First`'s value into `Second`'s input.
    template<typename First, typename Project, typename Second>
    concept Chainable = Indicator<First> && Indicator<Second> && std::invocable<const Project&, const typename First::Output&>
                        && std::convertible_to<std::invoke_result_t<const Project&, const typename First::Output&>, typename Second::Input>;

    // An indicator of an indicator: each input updates `First`, and, once it is ready, its value,
    // through `Project`, updates `Second`, whose value is the chain's. E.g. the RSI of an EMA,
    // or an EMA of MACD's histogram. An indicator itself, so chains nest.
    template<typename First, typename Project, typename Second>
        requires Chainable<First, Project, Second>
    class Chain final {
    public:
        using Input = typename First::Input;
        using Output = typename Second::Output;

        Chain(First first, Project project, Second second):
            _first(std::move(first)),
            _project(std::move(project)),
            _second(std::move(second)) {}

        void update(const Input& input) {
            _first.update(input);
            if (_first.ready()) {
                _second.update(std::invoke(_project, _first.value()));
            }
        }

        void reset() noexcept {
            _first.reset();
            _second.reset();
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _second.ready();
        }

        [[nodiscard]]
        const Output& value() const noexcept {
            return _second.value();
        }

        [[nodiscard]]
        const First& first() const noexcept {
            return _first;
        }

        [[nodiscard]]
        const Second& second() const noexcept {
            return _second;
        }

    private:
        First _first;
        Project _project;
        Second _second;
    };

    // `second` of `first`'s value: `first`'s Output must convert to `second`'s Input.
    template<typename First, typename Second>
        requires Chainable<First, Identity, Second>
    [[nodiscard]]
    Chain<First, Identity, Second> chain(First first, Second second) {
        return Chain<First, Identity, Second>(std::move(first), Identity{}, std::move(second));
    }

    // `second` of what `project` takes from `first`'s value, such as a field of a struct.
    template<typename First, typename Project, typename Second>
        requires Chainable<First, Project, Second>
    [[nodiscard]]
    Chain<First, Project, Second> chain(First first, Project project, Second second) {
        return Chain<First, Project, Second>(std::move(first), std::move(project), std::move(second));
    }
}
