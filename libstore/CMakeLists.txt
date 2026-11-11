# Reading market data from files, for backtests and the viewer: Parquet files of trades, quotes,
# order books, funding rates, liquidations or bars, read a row at a time into the model's
# values, as a backtest's data sources take them (sim::ReaderSource). And writing them: a ParquetWriter of any type with a model Schema.
# Arrow stays private: its headers are only in the sources, and details/ParquetRows.h.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")
# Except the sink ParquetWriter's template writes to, which has nothing of Arrow.
list(APPEND HEADERS lib/store/details/ParquetSink.h)

add_library(store STATIC
        lib/store/csv/CsvDump.cpp
        lib/store/details/ArrowDecimal.cpp
        lib/store/details/ParquetFooter.cpp
        lib/store/details/ParquetRows.cpp
        lib/store/details/ParquetSink.cpp
        lib/store/metadata/BarTypeMetadata.cpp
        lib/store/metadata/FileMetadata.cpp
        lib/store/metadata/FileSummary.cpp
        lib/store/metadata/InstrumentMetadata.cpp
        lib/store/reader/BarReader.cpp
        lib/store/reader/BookReader.cpp
        lib/store/reader/FundingReader.cpp
        lib/store/reader/LiquidationReader.cpp
        lib/store/reader/QuoteReader.cpp
        lib/store/reader/TradeReader.cpp
        lib/store/recording/AvailableBars.cpp
        lib/store/recording/BarHistoryFiles.cpp
        lib/store/recording/RecordingFiles.cpp
        lib/store/writer/BookWriter.cpp
        lib/store/writer/RotatingBookWriter.cpp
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
