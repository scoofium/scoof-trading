# Each reads a file of data/ by default, the recordings in the repository; any other of the same
# layout can be given instead.
set(SCOOF_DATA_DIR ${PROJECT_SOURCE_DIR}/data)

add_executable(read_trades read_trades.cpp)
strict_build_mode(read_trades)
target_link_libraries(read_trades PRIVATE store)
target_compile_definitions(read_trades PRIVATE SCOOF_DATA_DIR="${SCOOF_DATA_DIR}")

add_executable(replay_bars replay_bars.cpp)
strict_build_mode(replay_bars)
target_link_libraries(replay_bars PRIVATE store sim)
target_compile_definitions(replay_bars PRIVATE SCOOF_DATA_DIR="${SCOOF_DATA_DIR}")

add_executable(scan_absorption scan_absorption.cpp)
strict_build_mode(scan_absorption)
target_link_libraries(scan_absorption PRIVATE store sim engine)
target_compile_definitions(scan_absorption PRIVATE SCOOF_DATA_DIR="${SCOOF_DATA_DIR}")

# Reads only a file's metadata, through Arrow's Parquet reader itself.
add_executable(parquet_columns parquet_columns.cpp)
strict_build_mode(parquet_columns)
target_link_libraries(parquet_columns PRIVATE Parquet::parquet)
