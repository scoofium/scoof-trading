# Prints the cost of logging at percentiles; has its own main().
add_executable(log_bench log_bench.cpp)
strict_build_mode(log_bench)
target_link_libraries(log_bench PRIVATE log)
