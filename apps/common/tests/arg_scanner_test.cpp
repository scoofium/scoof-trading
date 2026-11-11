// Tests for ArgScanner: a command line, an argument at a time, as every program reads it.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "cli/ArgScanner.h"
#include "cli/OptionErrc.h"

namespace {
    using scoof::cli::ArgScanner;
    using scoof::cli::OptionErrc;

    // What `args` scan to, as "operand", "-option" and "-option=value" for those taking a value
    // as `valued` says.
    std::vector<std::string> scanned(const std::vector<std::string_view>& args, const std::vector<std::string_view>& valued) {
        ArgScanner scanner(args);
        std::vector<std::string> out;
        while (const auto arg = scanner.next()) {
            if (scanner.operand()) {
                out.emplace_back(*arg);
            } else if (std::ranges::contains(valued, *arg)) {
                const auto value = scanner.value();
                out.push_back(value ? std::string(*arg) + "=" + std::string(*value) : "error: " + value.error().detail);
            } else {
                out.push_back("option " + std::string(*arg));
            }
        }
        return out;
    }
}

TEST(ArgScannerTest, TellsOptionsTheirValuesAndOperandsApart) {
    EXPECT_EQ(scanned({"a.parquet", "--raw", "--head", "10", "b.parquet", "-", "-h"}, {"--head"}),
              (std::vector<std::string>{"a.parquet", "option --raw", "--head=10", "b.parquet", "-", "option -h"}));
}

TEST(ArgScannerTest, AfterTwoDashesEverythingIsAnOperand) {
    EXPECT_EQ(scanned({"--raw", "--", "--head", "-x", "--"}, {"--head"}), (std::vector<std::string>{"option --raw", "--head", "-x", "--"}));
}

TEST(ArgScannerTest, AValueMustBeThereAndNoOption) {
    // "--out --help" is no directory named "--help": --help is read as the option it is.
    EXPECT_EQ(scanned({"--out", "--help"}, {"--out"}), (std::vector<std::string>{"error: --out needs a value", "option --help"}));
    EXPECT_EQ(scanned({"--out"}, {"--out"}), (std::vector<std::string>{"error: --out needs a value"}));
    // One dash is a value, as of a number its option refuses.
    EXPECT_EQ(scanned({"--head", "-1"}, {"--head"}), (std::vector<std::string>{"--head=-1"}));

    const std::vector<std::string_view> args{"--out"};
    ArgScanner scanner(args);
    ASSERT_TRUE(scanner.next());
    const auto value = scanner.value();
    ASSERT_FALSE(value);
    EXPECT_EQ(value.error().errc, OptionErrc::missing_value);
}

TEST(ArgScannerTest, SaysWhatIsNoOption) {
    const std::vector<std::string_view> args{"--verbose"};
    ArgScanner scanner(args);
    ASSERT_TRUE(scanner.next());
    const auto unknown = scanner.unknown();
    EXPECT_EQ(unknown.errc, OptionErrc::unknown_option);
    EXPECT_EQ(unknown.detail, "--verbose: no such option");
}
