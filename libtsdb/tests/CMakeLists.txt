# Lines, tables and statements checked as text and bytes: none needs a server.
add_test_executable(tsdb_row_writer_test    row/row_writer_test.cpp         LIBS tsdb)
add_test_executable(tsdb_book_rows_test     book/book_rows_test.cpp         LIBS tsdb)
add_test_executable(tsdb_table_schemas_test table/table_schemas_test.cpp    LIBS tsdb)
add_test_executable(tsdb_questdb_create_table_test questdb/create_table_test.cpp LIBS tsdb_questdb)

# The sink, of no database's backend, its lines sent to a local server that takes them as QuestDB
# does; and QuestDB's backend, against it.
add_test_executable(tsdb_sink_test         sink/tsdb_sink_test.cpp    LIBS tsdb tsdb_test_support TIMEOUT 60)
add_test_executable(tsdb_sending_loop_test sink/sending_loop_test.cpp LIBS tsdb TIMEOUT 60)
add_test_executable(tsdb_questdb_test      questdb/questdb_test.cpp   LIBS tsdb_questdb tsdb_test_support TIMEOUT 60)
