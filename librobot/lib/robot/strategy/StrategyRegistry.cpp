#include "robot/strategy/StrategyRegistry.h"

#include <format>
#include <utility>

namespace scoof::robot {
    bool StrategyRegistry::add(StrategyFactory factory) {
        if (find(factory.name) != nullptr) {
            return false;
        }
        _factories.push_back(std::make_unique<const StrategyFactory>(std::move(factory)));
        return true;
    }

    const StrategyFactory* StrategyRegistry::find(const std::string_view name) const noexcept {
        for (const auto& factory: _factories) {
            if (factory->name == name) {
                return factory.get();
            }
        }
        return nullptr;
    }

    std::string StrategyRegistry::names() const {
        std::string out;
        for (const auto& factory: _factories) {
            out += out.empty() ? "" : ", ";
            out += factory->name;
        }
        return out;
    }

    std::string StrategyRegistry::usage() const {
        std::string out = "  strategies, by the \"strategy\" of the file, the first unless given, each with its \"params\":";
        for (const auto& factory: _factories) {
            out += std::format("\n    {}: {}", factory->name, factory->about);
            for (const StrategyParam& own: factory->params) {
                if (own.flag) {
                    out += std::format("\n      \"{}\": {}  {}", own.name, own.fallback, own.help);
                } else if (own.instrument) {
                    out += std::format("\n      \"{}\": the program's unless given  {}", own.name, own.help);
                } else {
                    out += std::format("\n      \"{}\": {}  {}", own.name, own.fallback, own.help);
                }
            }
        }
        return out;
    }
}
