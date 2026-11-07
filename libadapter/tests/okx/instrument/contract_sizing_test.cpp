#include <gtest/gtest.h>

#include <optional>

#include "adapter/okx/instrument/ContractSizing.h"
#include "model/domain/Currency.h"
#include "model/instrument/Instrument.h"

namespace {
    using scoof::Currency;
    using scoof::CurrencyPair;
    using scoof::CryptoPerpetual;
    using scoof::InstrumentId;
    using scoof::InstrumentSpec;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::okx::contracts_of;
    using scoof::adapter::okx::quantity_of;
    using scoof::protocol::Decimal;

    const Currency BTC = *Currency::from(8, "BTC");
    const Currency USDT = *Currency::from(2, "USDT");

    // Prices at 0.1, sizes at 0.0001 BTC.
    InstrumentSpec spec(const char* id) {
        return *InstrumentSpec::from(*InstrumentId::from(id), Price<>(1, 1), Quantity<>(1, 4), Quantity<>(1, 4));
    }

    const scoof::Instrument SWAP = *CryptoPerpetual::from(spec("BTC-USDT-SWAP.OKX"), BTC, USDT, USDT, Quantity<>(1, 2)); // 0.01 BTC a contract
    const scoof::Instrument ODD = *CryptoPerpetual::from(spec("ODD-USDT-SWAP.OKX"), BTC, USDT, USDT, Quantity<>(3, 2));  // 0.03
    const scoof::Instrument SPOT = *CurrencyPair::from(spec("BTC-USDT.OKX"), BTC, USDT);
}

TEST(OkxContractSizing, QuantitiesAreContractsTimesTheContractSize) {
    EXPECT_EQ(quantity_of(SWAP, Decimal(25, 1)), Quantity<>(250, 4)); // 2.5 contracts are 0.025 BTC
    EXPECT_EQ(quantity_of(ODD, Decimal(2, 0)), Quantity<>(600, 4));
    EXPECT_EQ(quantity_of(SWAP, Decimal(1, 3)), std::nullopt) << "finer than the size precision";
    EXPECT_EQ(quantity_of(SWAP, Decimal(-1, 0)), std::nullopt);
    // Spot is sized as the model sizes it.
    EXPECT_EQ(quantity_of(SPOT, Decimal(15, 4)), Quantity<>(15, 4));
}

TEST(OkxContractSizing, ContractsAreTheInverseOfQuantity) {
    EXPECT_EQ(contracts_of(SWAP, Quantity<>(25, 3)), Decimal(25, 1)); // 0.025 BTC is 2.5
    EXPECT_EQ(contracts_of(SWAP, Quantity<>(3, 0)), Decimal(300, 0));
    EXPECT_EQ(contracts_of(SWAP, Quantity<>(1, 4)), Decimal(1, 2));
    EXPECT_EQ(contracts_of(SWAP, Quantity<>(0, 3)), Decimal(0, 0));
    EXPECT_EQ(contracts_of(ODD, Quantity<>(6, 2)), Decimal(2, 0));
    EXPECT_EQ(contracts_of(ODD, Quantity<>(1, 2)), std::nullopt); // a third
    EXPECT_EQ(contracts_of(SPOT, Quantity<>(15, 4)), Decimal(15, 4));
}
