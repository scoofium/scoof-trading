#include <gtest/gtest.h>

#include "tools/net/HostPort.h"

TEST(HostPortTest, AHostAndPerhapsAPort) {
    const auto alone = scoof::parse_host_port("redis.local");
    ASSERT_TRUE(alone);
    EXPECT_EQ(alone->host, "redis.local");
    EXPECT_TRUE(alone->port.empty());

    const auto both = scoof::parse_host_port("10.0.0.5:6380");
    ASSERT_TRUE(both);
    EXPECT_EQ(both->host, "10.0.0.5");
    EXPECT_EQ(both->port, "6380");

    const auto ipv6 = scoof::parse_host_port("[::1]:6379");
    ASSERT_TRUE(ipv6);
    EXPECT_EQ(ipv6->host, "::1");
    EXPECT_EQ(ipv6->port, "6379");
    EXPECT_EQ(scoof::parse_host_port("[::1]")->host, "::1");
}

TEST(HostPortTest, WhatIsNoAddressIsRefused) {
    for (const auto* text: {"", ":6379", "host:", "host:0", "host:65536", "host:63a", "[::1", "[::1]x", "[::1]:", "[]:6379"}) {
        EXPECT_FALSE(scoof::parse_host_port(text)) << text;
    }
    static_assert(scoof::parse_host_port("h:1")->port == "1"); // usable where constants are
}
