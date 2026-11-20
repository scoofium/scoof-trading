# The event loop, its timers and signals.
add_test_executable(io_context_test   io/io_context_test.cpp   LIBS connect TIMEOUT 60)
add_test_executable(signal_watch_test io/signal_watch_test.cpp LIBS connect TIMEOUT 60)

# Against servers on the loopback addresses.
add_test_executable(ws_local_test    ws/ws_local_test.cpp       LIBS connect_test_support TIMEOUT 60)
add_test_executable(https_local_test https/https_local_test.cpp LIBS connect_test_support TIMEOUT 60)

# The InfluxDB Line Protocol: its lines, on bytes alone, and the client, against a local server
# that answers as QuestDB does.
add_test_executable(ilp_buffer_test ilp/ilp_buffer_test.cpp LIBS connect)
add_test_executable(ilp_client_test ilp/ilp_client_test.cpp LIBS connect_test_support TIMEOUT 60)

# Against real servers over the internet: `ctest -LE network` skips them.
add_test_executable(ws_client_test    ws/ws_client_test.cpp       LIBS connect_test_support LABEL network TIMEOUT 60)
add_test_executable(https_client_test https/https_client_test.cpp LIBS connect_test_support LABEL network TIMEOUT 60)

# The Redis client, against a local server that speaks enough of Redis's protocol.
add_test_executable(redis_reply_test redis/redis_reply_test.cpp LIBS connect_redis)
add_test_executable(redis_local_test redis/redis_local_test.cpp LIBS connect_redis connect_test_support TIMEOUT 60)
add_test_executable(redis_streams_test       redis/stream/redis_streams_test.cpp       LIBS connect_redis)
add_test_executable(redis_stream_reader_test redis/stream/redis_stream_reader_test.cpp LIBS connect_redis connect_test_support TIMEOUT 60)
