#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <string>
#include <string_view>

#include "str/CStream.h"

using scoof::CStream;
using namespace std::string_view_literals;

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
        EXPECT_TRUE(stream.view().starts_with("1.5 -0.1 1e+300 inf -1.189731495357231765e+4932"sv)) << stream.view();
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
}
