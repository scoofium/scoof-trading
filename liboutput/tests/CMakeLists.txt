add_test_executable(spsc_ring_test    details/spsc_ring_test.cpp   LIBS output TIMEOUT 120)
add_test_executable(async_writer_test writer/async_writer_test.cpp LIBS output TIMEOUT 120)
add_test_executable(output_reporter_test report/reporter_test.cpp     LIBS output TIMEOUT 120)
