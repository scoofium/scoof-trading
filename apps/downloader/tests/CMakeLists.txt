add_test_executable(downloader_options_test downloader_options_test.cpp LIBS downloader)
add_test_executable(downloader_plan_test download_plan_test.cpp LIBS downloader)
add_test_executable(downloader_paced_fetch_test paced_fetch_test.cpp LIBS downloader)
add_test_executable(downloader_download_test download_test.cpp LIBS downloader)
# Reads back what it writes with Arrow, so links it itself, as libstore's tests do.
add_test_executable(downloader_bars_file_test bars_file_test.cpp LIBS downloader Parquet::parquet)
# Against the real exchanges, read back with Arrow too.
add_test_executable(downloader_download_network_test download_network_test.cpp LIBS downloader adapter_bybit adapter_okx Parquet::parquet LABEL network TIMEOUT 120)
