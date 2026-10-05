# Prints the cost of handing output on at percentiles; has its own main().
add_executable(output_bench output_bench.cpp)
strict_build_mode(output_bench)
target_link_libraries(output_bench PRIVATE output)
