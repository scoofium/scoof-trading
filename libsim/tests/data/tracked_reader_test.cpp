// Tests for TrackedReader: that it writes down how far its reader got, and why it stopped.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "sim/data/ReadProgress.h"
#include "sim/data/TrackedReader.h"

namespace {
    using scoof::sim::ReadProgress;
    using scoof::sim::TrackedReader;

    // Gives `items`, then fails with `fails` if set, as a reader of a file cut short would.
    class ScriptedReader final {
    public:
        ScriptedReader(std::vector<int> items, std::optional<std::string> fails):
            _items(std::move(items)),
            _fails(std::move(fails)) {}

        [[nodiscard]]
        std::optional<int> next() {
            if (_next == _items.size()) {
                _error = _fails;
                return std::nullopt;
            }
            return _items[_next++];
        }

        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _next;
        }

        [[nodiscard]]
        std::uint64_t skipped() const noexcept {
            return 2;
        }

        [[nodiscard]]
        const std::optional<std::string>& error() const noexcept {
            return _error;
        }

    private:
        std::vector<int> _items;
        std::optional<std::string> _fails;
        std::optional<std::string> _error;
        std::size_t _next = 0;
    };
}

TEST(TrackedReaderTest, ItWritesDownHowFarItGot) {
    ReadProgress<std::string> progress;
    TrackedReader<ScriptedReader> reader(ScriptedReader({1, 2, 3}, std::nullopt), progress);
    EXPECT_EQ(reader.next(), 1);
    EXPECT_EQ(progress.items, 1u);
    EXPECT_EQ(progress.skipped, 2u); // as the reader counts what it left out
    EXPECT_EQ(reader.next(), 2);
    EXPECT_EQ(reader.next(), 3);
    EXPECT_FALSE(reader.next());
    EXPECT_EQ(progress.items, 3u);
    EXPECT_FALSE(progress.error); // read through
}

TEST(TrackedReaderTest, ItWritesDownWhyItStoppedEarly) {
    ReadProgress<std::string> progress;
    TrackedReader<ScriptedReader> reader(ScriptedReader({1}, "truncated"), progress);
    EXPECT_EQ(reader.next(), 1);
    EXPECT_FALSE(reader.next());
    EXPECT_EQ(progress.items, 1u);
    EXPECT_EQ(progress.error, "truncated");
}
