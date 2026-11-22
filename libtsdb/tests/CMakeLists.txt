# Lines and statements checked as text and bytes: none needs a server.
add_test_executable(tsdb_row_writer_test   row/row_writer_test.cpp     LIBS tsdb)
add_test_executable(tsdb_book_rows_test    book/book_rows_test.cpp     LIBS tsdb)
add_test_executable(tsdb_create_table_test ddl/create_table_test.cpp   LIBS tsdb)

# The sink, against a local server that answers as QuestDB does.
add_test_executable(tsdb_sink_test         sink/tsdb_sink_test.cpp   LIBS tsdb tsdb_test_support TIMEOUT 60)
add_test_executable(tsdb_sending_loop_test sink/sending_loop_test.cpp LIBS tsdb TIMEOUT 60)
