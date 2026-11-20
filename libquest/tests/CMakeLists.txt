# Lines and statements checked as text and bytes: none needs a server.
add_test_executable(quest_row_writer_test   row/row_writer_test.cpp     LIBS quest)
add_test_executable(quest_book_rows_test    book/book_rows_test.cpp     LIBS quest)
add_test_executable(quest_create_table_test ddl/create_table_test.cpp   LIBS quest)
