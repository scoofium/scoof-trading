# Lines and statements checked as text and bytes: none needs a server.
add_test_executable(quest_row_writer_test   row/row_writer_test.cpp     LIBS quest)
add_test_executable(quest_book_rows_test    book/book_rows_test.cpp     LIBS quest)
add_test_executable(quest_create_table_test ddl/create_table_test.cpp   LIBS quest)

# The sink, against a local server that answers as QuestDB does.
add_test_executable(quest_sink_test         sink/quest_sink_test.cpp   LIBS quest quest_test_support TIMEOUT 60)
add_test_executable(quest_sending_loop_test sink/sending_loop_test.cpp LIBS quest TIMEOUT 60)
