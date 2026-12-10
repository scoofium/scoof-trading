#pragma once

namespace scoof {
    // The lambdas `Fs` as one function object, each called for the arguments it takes: what
    // std::visit is given to handle each alternative of a variant by a lambda of its own.
    //
    //   std::visit(Overloaded{
    //       [](const MatchFill& fill) { ... },
    //       [](const MatchCancel& cancel) { ... },
    //   }, event);
    //
    // Where code does something for every alternative, a lambda each and none taking `auto`
    // makes a variant that gains an alternative fail to compile until each such place handles
    // it, where a chain of std::get_if would pass it over. Where code wants one alternative
    // alone, std::get_if says so more plainly. A value, of whichever thread holds it.
    template<typename... Fs>
    struct Overloaded final: Fs... {
        using Fs::operator()...;
    };
}
