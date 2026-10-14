# Reading market data from files, for backtests: Parquet files of trades, quotes, order books or
# funding rates, read a row at a time into the model's values, as a backtest's data sources take
# them (sim::ReaderSource).
# Arrow, which reads them, stays private: its headers are only in details/ and the sources.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")

add_library(store STATIC
        lib/store/BookReader.cpp
        lib/store/FundingReader.cpp
        lib/store/QuoteReader.cpp
        lib/store/TradeReader.cpp
        lib/store/details/ParquetRows.cpp
)
target_sources(store PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(store PUBLIC cxx_std_23)
target_include_directories(store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(store PUBLIC model PRIVATE Parquet::parquet)

strict_build_mode(store)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif ()
