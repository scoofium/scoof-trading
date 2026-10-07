# The tests write the files they read with Arrow's Parquet writer, so link it themselves.
add_test_executable(store_reader_test reader_test.cpp LIBS store sim Parquet::parquet)
