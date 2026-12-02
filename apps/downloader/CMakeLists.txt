# The bars downloader: a venue's bars of the past, fetched over its REST API and written to Parquet
# files, a file a day. The library is what downloads, knowing no venue; the program is all that
# knows the venues.
file(GLOB DOWNLOADER_HEADERS CONFIGURE_DEPENDS lib/downloader/*.h)

add_library(downloader STATIC
        lib/downloader/BarsFile.cpp
        lib/downloader/DownloadPlan.cpp
        lib/downloader/DownloaderOptions.cpp
        lib/downloader/PacedFetch.cpp
)
target_sources(downloader PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${DOWNLOADER_HEADERS}
)
target_compile_features(downloader PUBLIC cxx_std_23)
target_include_directories(downloader PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# cli for the command line, liboutput for the log, store for the files' layout and writing
# them, and adapter_common for what a feed answers and, through libconnect, the loop a download
# runs on.
target_link_libraries(downloader PUBLIC cli output model store adapter_common)

strict_build_mode(downloader)

# The program, as the examples are: not in builds without them. It links every venue's adapter.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_downloader app/main.cpp)
    strict_build_mode(scoof_downloader)
    target_link_libraries(scoof_downloader PRIVATE downloader adapter_binance adapter_bybit adapter_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
