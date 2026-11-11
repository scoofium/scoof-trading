// Tests for the bar type in a Parquet file's metadata: written as BarType::to_string() writes
// it, read back as it was, and refused when it is not as written.

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "model/bar/BarType.h"
#include "store/StoreErrc.h"
#include "store/metadata/BarTypeMetadata.h"
#include "store/metadata/FileMetadata.h"

namespace {
    using namespace scoof;
    using store::FileMetadata;

    const BarType MINUTES = *BarType::from("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
}

TEST(BarTypeMetadataTest, ReadsBackAsItWas) {
    const FileMetadata metadata = store::bar_type_metadata(MINUTES);
    EXPECT_EQ(store::metadata_value(metadata, "scoof.bars.type"), "BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
    const auto read = store::bar_type_from_metadata(metadata);
    ASSERT_TRUE(read) << read.error().detail;
    EXPECT_EQ(*read, std::optional(MINUTES));
}

TEST(BarTypeMetadataTest, NoKeyIsNoBarType) {
    const auto none = store::bar_type_from_metadata({{"scoof.instrument.id", "BTC-USDT-SWAP.OKX"}});
    ASSERT_TRUE(none) << none.error().detail;
    EXPECT_FALSE(*none);
}

TEST(BarTypeMetadataTest, WhatIsNotAsWrittenIsRefusedByItsKey) {
    for (const std::string text: {"", "minutes", "BTC-USDT-SWAP.OKX-1-MINUTE-LAST", "BTC-USDT-SWAP.OKX-01-MINUTE-LAST-EXTERNAL"}) {
        const auto refused = store::bar_type_from_metadata({{"scoof.bars.type", text}});
        ASSERT_FALSE(refused) << text;
        EXPECT_EQ(refused.error().errc, store::StoreErrc::invalid_value);
        EXPECT_NE(refused.error().detail.find("scoof.bars.type"), std::string::npos) << refused.error().detail;
    }
}
