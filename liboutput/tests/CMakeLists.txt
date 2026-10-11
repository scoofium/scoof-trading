add_test_executable(spsc_ring_test    details/spsc_ring_test.cpp   LIBS output TIMEOUT 120)
add_test_executable(async_writer_test writer/async_writer_test.cpp LIBS output TIMEOUT 120)
add_test_executable(record_file_test  record/record_file_test.cpp  LIBS output TIMEOUT 120)
