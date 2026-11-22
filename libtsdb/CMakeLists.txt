# The model's values as lines of InfluxDB Line Protocol, for a time-series database: a row of a
# table for each trade, quote, bar, funding rate, liquidation or fill, through the type's model
# Schema, so that its columns are those it has in Parquet; each instrument's book after every
# update, its top levels as arrays; and each table as data (table/TableSchema), which a backend
# makes as its database's DDL says. And sink/, where a program writes them: the tables made
# through the backend, the lines sent by libconnect's IlpClient from a thread of its own. It
# knows no database: each is a backend (backend/TsdbBackend) in a target of its own, below.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/tsdb/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")
list(FILTER HEADERS EXCLUDE REGEX "/questdb/")
# Except what the row writer's templates and the tables' share, which is of the model alone.
list(APPEND HEADERS lib/tsdb/details/ColumnOf.h)

add_library(tsdb STATIC
        lib/tsdb/book/BookRows.cpp
        lib/tsdb/sink/TableSetup.cpp
        lib/tsdb/sink/TsdbSink.cpp
        lib/tsdb/table/TableSchemas.cpp
)
target_sources(tsdb PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(tsdb PUBLIC cxx_std_23)
target_include_directories(tsdb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# liboutput is the Reporter the sink tells of failing through.
target_link_libraries(tsdb PUBLIC model connect output tools)

strict_build_mode(tsdb)

# QuestDB, the backend of what is QuestDB's own: its CREATE TABLE, made through its /exec, and
# where its ILP over HTTP takes lines. A target of its own, as a venue's adapter is, so that a
# program links only the database it writes to.
file(GLOB QUESTDB_HEADERS CONFIGURE_DEPENDS lib/tsdb/questdb/*.h)

add_library(tsdb_questdb STATIC
        lib/tsdb/questdb/CreateTable.cpp
        lib/tsdb/questdb/ExecTableMaker.cpp
        lib/tsdb/questdb/QuestDb.cpp
)
target_sources(tsdb_questdb PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${QUESTDB_HEADERS}
)
target_compile_features(tsdb_questdb PUBLIC cxx_std_23)
target_link_libraries(tsdb_questdb PUBLIC tsdb connect)

strict_build_mode(tsdb_questdb)

# What tests of libtsdb and of the programs on it share: a server that answers as QuestDB does,
# and a backend that makes its tables as a test says.
add_library(tsdb_test_support INTERFACE)
target_include_directories(tsdb_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(tsdb_test_support INTERFACE connect_test_support)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
