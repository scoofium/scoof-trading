# The tests write the files they read with Arrow's Parquet writer, so link it themselves.
add_test_executable(store_reader_test      reader/reader_test.cpp      LIBS store sim Parquet::parquet)
add_test_executable(store_book_reader_test reader/book_reader_test.cpp LIBS store Parquet::parquet)
add_test_executable(store_bar_reader_test  reader/bar_reader_test.cpp  LIBS store Parquet::parquet)
add_test_executable(store_funding_reader_test reader/funding_reader_test.cpp LIBS store Parquet::parquet)
add_test_executable(store_parquet_writer_test writer/parquet_writer_test.cpp LIBS store Parquet::parquet)
add_test_executable(store_rotating_writer_test writer/rotating_writer_test.cpp LIBS store)
add_test_executable(store_async_recorder_test writer/async_recorder_test.cpp LIBS store)
add_test_executable(store_recording_files_test recording/recording_files_test.cpp LIBS store)
