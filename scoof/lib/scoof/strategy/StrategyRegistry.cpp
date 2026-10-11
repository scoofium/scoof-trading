#include "scoof/strategy/StrategyRegistry.h"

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

    bool StrategyRegistry::has_param(const std::string_view name) const noexcept {
        for (const auto& factory: _factories) {
            if (factory->has_param(name)) {
                return true;
            }
        }
        return false;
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
        std::string out = "  strategies (--strategy NAME, the first unless given), each with its own options:";
        for (const auto& factory: _factories) {
            out += std::format("\n    {}: {}", factory->name, factory->about);
            for (const StrategyParam& param: factory->params) {
                out += std::format("\n      --{} VALUE  {} (default {})", param.name, param.help, param.fallback);
            }
        }
        return out;
    }
}
