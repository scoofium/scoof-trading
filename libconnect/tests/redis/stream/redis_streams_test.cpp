// Tests of reading the replies of the stream commands, which need no server.

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "connect/redis/error/RedisError.h"
#include "connect/redis/message/RedisNode.h"
#include "connect/redis/message/RedisReplies.h"
#include "connect/redis/stream/RedisStreamEntry.h"
#include "connect/redis/stream/RedisStreams.h"

namespace {
    using scoof::redis::RedisNode;
    using scoof::redis::RedisReplies;
    using scoof::redis::RedisStreamEntry;
    using scoof::redis::RedisType;
    using scoof::redis::errc;
    using scoof::redis::range_entries;
    using scoof::redis::read_entries;

    RedisNode node(const RedisType type, const std::size_t depth, const std::string_view value = {}, const std::size_t size = 0) {
        return {.type = type, .size = size, .depth = depth, .value = value};
    }

    // The nodes of an entry [id, [name, value]] at `depth`.
    void add_entry(std::vector<RedisNode>& nodes, const std::size_t depth, const std::string_view id, const std::string_view name, const std::string_view value) {
        nodes.push_back(node(RedisType::array, depth, {}, 2));
        nodes.push_back(node(RedisType::blob_string, depth + 1, id));
        nodes.push_back(node(RedisType::array, depth + 1, {}, 2));
        nodes.push_back(node(RedisType::blob_string, depth + 2, name));
        nodes.push_back(node(RedisType::blob_string, depth + 2, value));
    }
}

TEST(RedisStreamsTest, RangeRepliesGiveTheirEntriesInOrder) {
    std::vector<RedisNode> nodes{node(RedisType::array, 0, {}, 2)};
    add_entry(nodes, 1, "1-0", "price", "100");
    add_entry(nodes, 1, "2-0", "price", "101");
    const RedisReplies replies(nullptr, std::move(nodes));

    const auto entries = range_entries(replies[0]);
    ASSERT_TRUE(entries);
    ASSERT_EQ(entries->size(), 2u);
    EXPECT_EQ((*entries)[0].id(), "1-0");
    EXPECT_EQ((*entries)[1].id(), "2-0");
    ASSERT_EQ((*entries)[1].size(), 1u);
    EXPECT_EQ((*entries)[1].name(0), "price");
    EXPECT_EQ((*entries)[1].value(0), "101");
    EXPECT_EQ((*entries)[1].find("price"), "101");
    EXPECT_FALSE((*entries)[1].find("size"));
}

TEST(RedisStreamsTest, ReadRepliesGiveTheEntriesOfTheKeyAskedFor) {
    // RESP3: {"other": [...], "fills": [...]}
    std::vector<RedisNode> map{node(RedisType::map, 0, {}, 2), node(RedisType::blob_string, 1, "other"), node(RedisType::array, 1, {}, 1)};
    add_entry(map, 2, "5-0", "a", "b");
    map.push_back(node(RedisType::blob_string, 1, "fills"));
    map.push_back(node(RedisType::array, 1, {}, 1));
    add_entry(map, 2, "7-0", "side", "buy");
    // RESP2: [["fills", [...]]]
    std::vector<RedisNode> pairs{node(RedisType::array, 0, {}, 1), node(RedisType::array, 1, {}, 2), node(RedisType::blob_string, 2, "fills"), node(RedisType::array, 2, {}, 1)};
    add_entry(pairs, 3, "8-0", "side", "sell");

    const RedisReplies resp3(nullptr, std::move(map));
    const auto fills = read_entries(resp3[0], "fills");
    ASSERT_TRUE(fills);
    ASSERT_EQ(fills->size(), 1u);
    EXPECT_EQ(fills->front().id(), "7-0");
    EXPECT_EQ(fills->front().find("side"), "buy");
    EXPECT_TRUE(read_entries(resp3[0], "missing").value().empty());

    const RedisReplies resp2(nullptr, std::move(pairs));
    const auto old = read_entries(resp2[0], "fills");
    ASSERT_TRUE(old);
    ASSERT_EQ(old->size(), 1u);
    EXPECT_EQ(old->front().find("side"), "sell");
}

TEST(RedisStreamsTest, NullReadIsNoEntries) {
    const RedisReplies replies(nullptr, {node(RedisType::null, 0)});
    const auto entries = read_entries(replies[0], "fills");
    ASSERT_TRUE(entries);
    EXPECT_TRUE(entries->empty());
}

TEST(RedisStreamsTest, DeletedEntryHasNoFields) {
    const RedisReplies replies(nullptr, {
        node(RedisType::array, 0, {}, 2),
        node(RedisType::blob_string, 1, "3-0"),
        node(RedisType::null, 1),
    });
    const auto entry = RedisStreamEntry::of(replies[0]);
    ASSERT_TRUE(entry);
    EXPECT_EQ(entry->id(), "3-0");
    EXPECT_EQ(entry->size(), 0u);
}

TEST(RedisStreamsTest, ErrorsAndOtherShapesAreFailures) {
    const RedisReplies replies(nullptr, {
        node(RedisType::simple_error, 0, "WRONGTYPE Operation against a key holding the wrong kind of value"),
        node(RedisType::number, 0, "5"),
        node(RedisType::array, 0, {}, 1),
        node(RedisType::blob_string, 1, "only an id"),
    });

    const auto error = range_entries(replies[0]);
    ASSERT_FALSE(error);
    EXPECT_EQ(error.error().error, errc::server_error);
    EXPECT_EQ(error.error().detail, "WRONGTYPE Operation against a key holding the wrong kind of value");
    EXPECT_EQ(read_entries(replies[0], "key").error().error, errc::server_error);
    EXPECT_EQ(range_entries(replies[1]).error().error, errc::unexpected_type);
    EXPECT_EQ(read_entries(replies[1], "key").error().error, errc::unexpected_type);
    EXPECT_EQ(RedisStreamEntry::of(replies[2]).error().error, errc::unexpected_type);
}
