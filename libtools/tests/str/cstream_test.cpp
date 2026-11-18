#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <string>
#include <string_view>
#include <vector>

#include "tools/decimal/Fixed.h"
#include "tools/str/CStream.h"

using scoof::CStream;
using namespace std::string_view_literals;

namespace geo {
    struct Point {
        int x;
        int y;
    };

    // Found by argument-dependent lookup.
    void write_to(CStream& out, const Point& point) {
        out << '(' << point.x << ", " << point.y << ')';
    }

    struct Size {
        int width;
        int height;
    };
}

template<>
struct std::formatter<geo::Size>: std::formatter<std::string_view> {
    template<typename FormatContext>
    auto format(const geo::Size& size, FormatContext& context) const {
        return std::format_to(context.out(), "{}x{}", size.width, size.height);
    }
};

namespace {
    template<typename T>
    concept Streamable = requires(CStream& stream, T value) { stream << value; };

    // Pointers would otherwise convert to bool, and nullptr to a const char*.
    static_assert(!Streamable<int*>);
    static_assert(!Streamable<const void*>);
    static_assert(!Streamable<std::nullptr_t>);
    static_assert(!Streamable<char16_t>);
    static_assert(!Streamable<wchar_t>);
    static_assert(Streamable<std::string>);
    static_assert(Streamable<geo::Point>);
    static_assert(Streamable<geo::Size>);
    static_assert(!Streamable<std::vector<int>*>);

    TEST(CStream, StartsEmpty) {
        const CStream stream;
        EXPECT_TRUE(stream.empty());
        EXPECT_EQ(stream.size(), 0U);
        EXPECT_EQ(stream.view(), ""sv);
        EXPECT_STREQ(stream.c_str(), "");
    }

    TEST(CStream, WritesText) {
        CStream stream;
        const std::string text = "string";
        stream << 'c' << ' ' << "literal" << ' ' << "view"sv << ' ' << text;
        EXPECT_EQ(stream.view(), "c literal view string"sv);
        EXPECT_STREQ(stream.c_str(), "c literal view string");
    }

    TEST(CStream, WritesBool) {
        CStream stream;
        stream << true << ' ' << false;
        EXPECT_EQ(stream.view(), "true false"sv);
    }

    TEST(CStream, WritesIntegers) {
        CStream stream;
        stream << 0 << ' ' << -42 << ' ' << 42U << ' '
               << static_cast<signed char>(-7) << ' ' << static_cast<unsigned char>(200) << ' '
               << std::numeric_limits<std::int64_t>::min() << ' '
               << std::numeric_limits<std::uint64_t>::max();
        EXPECT_EQ(stream.view(), "0 -42 42 -7 200 -9223372036854775808 18446744073709551615"sv);
    }

    TEST(CStream, WritesFloatingPoint) {
        CStream stream;
        stream << 1.5 << ' ' << -0.1F << ' ' << 1e300 << ' '
               << std::numeric_limits<double>::infinity() << ' '
               << -std::numeric_limits<long double>::max();
        // long double is x87 extended precision on most x86 targets, but plain double on Windows.
        constexpr auto expected = std::numeric_limits<long double>::digits == std::numeric_limits<double>::digits
                ? "1.5 -0.1 1e+300 inf -1.7976931348623157e+308"sv
                : "1.5 -0.1 1e+300 inf -1.189731495357231765e+4932"sv;
        EXPECT_TRUE(stream.view().starts_with(expected)) << stream.view();
    }

    TEST(CStream, ClearKeepsWorking) {
        CStream stream;
        stream << "first";
        stream.clear();
        EXPECT_TRUE(stream.empty());
        stream << "second";
        EXPECT_EQ(stream.view(), "second"sv);
    }

    TEST(CStream, BuildCopiesText) {
        CStream stream;
        stream << "a text long enough to go on the heap";
        const auto built = stream.build();
        stream.clear();
        EXPECT_EQ(built, "a text long enough to go on the heap"sv);
    }

    TEST(CStream, AllocatesFromResource) {
        std::array<std::byte, 1024> storage{};
        std::pmr::monotonic_buffer_resource resource(storage.data(), storage.size(), std::pmr::null_memory_resource());
        CStream stream(&resource);
        stream.reserve(512);
        stream << "a text long enough to go past the small string buffer";
        EXPECT_GE(static_cast<const void*>(stream.c_str()), static_cast<const void*>(storage.data()));
        EXPECT_LT(static_cast<const void*>(stream.c_str()), static_cast<const void*>(storage.data() + storage.size()));
    }

    TEST(CStream, WritesCString) {
        CStream stream;
        stream << scoof::CString("fixed") << ' ' << scoof::CString<>("a dynamic string on the heap");
        EXPECT_EQ(stream.view(), "fixed a dynamic string on the heap"sv);
    }

    TEST(CStream, WritesThroughWriteTo) {
        CStream stream;
        stream << "at " << geo::Point{1, -2};
        EXPECT_EQ(stream.view(), "at (1, -2)"sv);
    }

    TEST(CStream, WritesThroughFormatter) {
        CStream stream;
        stream << "size " << geo::Size{640, 480} << ' ' << std::vector{1, 2, 3};
        EXPECT_EQ(stream.view(), "size 640x480 [1, 2, 3]"sv);
    }

    TEST(CStream, WritesFixed) {
        CStream stream;
        stream << scoof::Fixed<>(12345, 2) << ' ' << scoof::SignedFixed(-5, 2) << ' ' << scoof::Fixed<>(150, 2);
        EXPECT_EQ(stream.view(), "123.45 -0.05 1.50"sv);
    }

    TEST(CStream, Formats) {
        CStream stream;
        stream << "price=";
        stream.format("{:>8}|{:04}|{:.2f}", scoof::Fixed<>(995, 2), 7, 0.125);
        EXPECT_EQ(stream.view(), "price=    9.95|0007|0.12"sv);
    }
}
