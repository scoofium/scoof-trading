// Tests of the Redis client's requests and replies, which need no server.

#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "connect/redis/error/RedisError.h"
#include "connect/redis/message/RedisNode.h"
#include "connect/redis/message/RedisReplies.h"
#include "connect/redis/message/RedisRequest.h"
#include "connect/redis/message/RedisType.h"

namespace {
    using scoof::redis::RedisNode;
    using scoof::redis::RedisReplies;
    using scoof::redis::RedisRequest;
    using scoof::redis::RedisType;
    using scoof::redis::errc;

    std::vector<std::string> to_vector(const std::span<const std::string> args) {
        return {args.begin(), args.end()};
    }

    RedisNode simple(const RedisType type, const std::string_view value, const std::size_t depth = 0) {
        return {.type = type, .size = 0, .depth = depth, .value = value};
    }

    RedisNode aggregate(const RedisType type, const std::size_t size, const std::size_t depth = 0) {
        return {.type = type, .size = size, .depth = depth, .value = {}};
    }
}

TEST(RedisRequestTest, CommandsKeepTheirArgumentsApart) {
    const std::vector<std::string> keys{"a", "b"};
    RedisRequest request("PING");
    request.push("SET", "price", 101.25, "PX", 5000).push_range("MGET", keys).push_range("SADD", "symbols", keys);

    ASSERT_EQ(request.commands(), 4u);
    EXPECT_EQ(to_vector(request.command(0)), (std::vector<std::string>{"PING"}));
    EXPECT_EQ(to_vector(request.command(1)), (std::vector<std::string>{"SET", "price", "101.25", "PX", "5000"}));
    EXPECT_EQ(to_vector(request.command(2)), (std::vector<std::string>{"MGET", "a", "b"}));
    EXPECT_EQ(to_vector(request.command(3)), (std::vector<std::string>{"SADD", "symbols", "a", "b"}));
}

TEST(RedisRequestTest, EmptyRequestHasNoCommands) {
    const RedisRequest request;
    EXPECT_TRUE(request.empty());
    EXPECT_EQ(request.commands(), 0u);
}

TEST(RedisRepliesTest, EachNodeAtDepthZeroStartsAReply) {
    const RedisReplies replies(nullptr, {
        simple(RedisType::simple_string, "OK"),
        aggregate(RedisType::array, 2),
        simple(RedisType::number, "1", 1),
        simple(RedisType::blob_string, "two", 1),
        simple(RedisType::null, ""),
    });

    ASSERT_EQ(replies.size(), 3u);
    EXPECT_EQ(replies[0].text().value(), "OK");
    EXPECT_EQ(replies[1].type(), RedisType::array);
    EXPECT_EQ(replies[1].nodes().size(), 3u);
    EXPECT_TRUE(replies[2].is_null());
}

TEST(RedisRepliesTest, AttributesAreLeftOut) {
    const RedisReplies replies(nullptr, {
        aggregate(RedisType::attribute, 1),
        simple(RedisType::simple_string, "key", 1),
        simple(RedisType::number, "7", 1),
        simple(RedisType::blob_string, "value"),
    });

    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0].text().value(), "value");
}

TEST(RedisRepliesTest, MovedRepliesStillViewTheirNodes) {
    RedisReplies replies(nullptr, {simple(RedisType::blob_string, "a"), simple(RedisType::blob_string, "b")});
    const RedisReplies moved(std::move(replies));
    ASSERT_EQ(moved.size(), 2u);
    EXPECT_EQ(moved[1].text().value(), "b");
}

TEST(RedisReplyTest, ElementsOfNestedAggregatesAreWholeReplies) {
    // [[1, 2], "x", {"k": "v"}]
    const RedisReplies replies(nullptr, {
        aggregate(RedisType::array, 3),
        aggregate(RedisType::array, 2, 1),
        simple(RedisType::number, "1", 2),
        simple(RedisType::number, "2", 2),
        simple(RedisType::blob_string, "x", 1),
        aggregate(RedisType::map, 1, 1),
        simple(RedisType::blob_string, "k", 2),
        simple(RedisType::blob_string, "v", 2),
    });

    const auto elements = replies[0].elements();
    ASSERT_EQ(elements.size(), 3u);
    const auto inner = elements[0].elements();
    ASSERT_EQ(inner.size(), 2u);
    EXPECT_EQ(inner[1].integer().value(), 2);
    EXPECT_EQ(elements[1].text().value(), "x");
    const auto map = elements[2].elements();
    ASSERT_EQ(map.size(), 2u);
    EXPECT_EQ(map[0].text().value(), "k");
    EXPECT_EQ(map[1].text().value(), "v");
    EXPECT_TRUE(map[1].elements().empty());
}

TEST(RedisReplyTest, NumbersAreReadFromNumbersAndStrings) {
    const RedisReplies replies(nullptr, {
        simple(RedisType::number, "-42"),
        simple(RedisType::blob_string, "17"),
        simple(RedisType::doublean, "2.5"),
        simple(RedisType::blob_string, "inf"),
        simple(RedisType::blob_string, "12abc"),
        simple(RedisType::boolean, "t"),
    });

    EXPECT_EQ(replies[0].integer().value(), -42);
    EXPECT_EQ(replies[1].integer().value(), 17);
    EXPECT_DOUBLE_EQ(replies[2].real().value(), 2.5);
    EXPECT_DOUBLE_EQ(replies[0].real().value(), -42.0);
    EXPECT_TRUE(std::isinf(replies[3].real().value()));
    EXPECT_EQ(replies[4].integer().error().error, errc::not_a_number);
    EXPECT_EQ(replies[2].integer().error().error, errc::unexpected_type);
    EXPECT_TRUE(replies[5].boolean().value());
    EXPECT_TRUE(replies[0].boolean().value()); // a number other than 0
    EXPECT_EQ(replies[1].boolean().error().error, errc::unexpected_type);
}

TEST(RedisReplyTest, ErrorsAndNullAreFailuresOfEveryAccessor) {
    const RedisReplies replies(nullptr, {
        simple(RedisType::simple_error, "WRONGTYPE Operation against a key holding the wrong kind of value"),
        simple(RedisType::null, ""),
        aggregate(RedisType::array, 0),
    });

    EXPECT_TRUE(replies[0].is_error());
    const auto failure = replies[0].integer().error();
    EXPECT_EQ(failure.error, errc::server_error);
    EXPECT_EQ(failure.detail, "WRONGTYPE Operation against a key holding the wrong kind of value");
    EXPECT_EQ(replies[1].text().error().error, errc::null_reply);
    EXPECT_EQ(replies[2].text().error().error, errc::unexpected_type);
    EXPECT_TRUE(replies[2].elements().empty());
}

TEST(RedisErrorTest, EveryCodeHasAMessage) {
    for (auto code = static_cast<int>(errc::timeout); code <= static_cast<int>(errc::ca_certificates_invalid); ++code) {
        EXPECT_FALSE(make_error_code(static_cast<errc>(code)).message().empty()) << code;
    }
    EXPECT_STREQ(scoof::redis::redis_category().name(), "scoof.redis");
}

TEST(RedisTypeTest, AggregatesAreKnown) {
    EXPECT_TRUE(is_aggregate(RedisType::map));
    EXPECT_FALSE(is_aggregate(RedisType::blob_string));
    EXPECT_EQ(to_string(RedisType::doublean), "double");
}
