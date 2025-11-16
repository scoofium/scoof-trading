#pragma once
#include <cmath>


namespace core {
    class Amount final {
        static constexpr auto PRECISION = 0.0000001;
        static constexpr auto MP = 10000000;

    public:
        template<std::floating_point T>
        constexpr Amount(T fp) noexcept: m_inner(fp) {}

        std::double_t raw() const noexcept {
            return static_cast<std::double_t>(std::roundl(m_inner*MP))/MP;
        }

        friend bool operator==(const Amount &a, const Amount &b) noexcept {
            return std::fabs(a.m_inner - b.m_inner) < PRECISION;
        }

        friend bool operator!=(const Amount &a, const Amount &b) noexcept {
            return !(a == b);
        }

        friend auto operator<(const Amount &a, const Amount &b) noexcept {
            return a.raw() < b.raw();
        }

        friend auto operator>(const Amount &a, const Amount &b) noexcept {
            return a.raw() > b.raw();
        }

    private:
        std::double_t m_inner;
    };
}
