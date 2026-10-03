# Runs against local TLS servers and prints latency percentiles; has its own main().
add_executable(connect_bench connect_bench.cpp)
strict_build_mode(connect_bench)
target_link_libraries(connect_bench PRIVATE connect Boost::beast ssl crypto)
target_include_directories(connect_bench PRIVATE ../tests)
