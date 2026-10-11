#include "robot/strategy/StrategyRegistry.h"

#include <format>
#include <utility>

namespace scoof::robot {
    bool StrategyRegistry::add(StrategyFactory factory) {
        if (find(factory.name) != nullptr) {
            return false;
        }
        for (const StrategyParam& own: factory.params) {
            if (const StrategyParam* other = param(own.name); other != nullptr && other->flag != own.flag) {
                return false;
            }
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

    const StrategyParam* StrategyRegistry::param(const std::string_view name) const noexcept {
        for (const auto& factory: _factories) {
            if (const StrategyParam* own = factory->param(name)) {
                return own;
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
        std::string out = "  strategies (--strategy NAME, the first unless given), each with its own options:";
        for (const auto& factory: _factories) {
            out += std::format("\n    {}: {}", factory->name, factory->about);
            for (const StrategyParam& own: factory->params) {
                if (own.flag) {
                    out += std::format("\n      --{}  {}", own.name, own.help);
                } else if (own.instrument) {
                    out += std::format("\n      --{} ID  {} (default: the program's)", own.name, own.help);
                } else {
                    out += std::format("\n      --{} VALUE  {} (default {})", own.name, own.help, own.fallback);
                }
            }
        }
        return out;
    }
}
