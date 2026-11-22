add_test_executable(collector_market_collector_test market_collector_test.cpp LIBS collector)
add_test_executable(collector_options_test collector_options_test.cpp LIBS collector)
add_test_executable(collector_recording_test recording_test.cpp LIBS collector)
add_test_executable(collector_instrument_pages_test instrument_pages_test.cpp LIBS collector)
# Against a local Redis-speaking server (connect_test_support's RedisTestServer).
add_test_executable(collector_publisher_test redis/collector_publisher_test.cpp LIBS collector_redis connect_test_support TIMEOUT 60)
# Against a local server that answers as QuestDB does.
add_test_executable(collector_tsdb_tap_test tsdb/tsdb_tap_test.cpp LIBS collector_tsdb tsdb_questdb tsdb_test_support TIMEOUT 60)
