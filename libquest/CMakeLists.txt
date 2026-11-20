# The model's values as lines of InfluxDB Line Protocol, for QuestDB: a row of a table for each
# trade, quote, bar, funding rate, liquidation or fill, through the type's model Schema, so that
# its columns are those it has in Parquet; each instrument's book after every update, its top
# levels as arrays; and the CREATE TABLE of each. Lines only: libconnect's IlpClient sends them.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")
# Except what the row writer's templates and the tables' share, which is of the model alone.
list(APPEND HEADERS lib/quest/details/ColumnOf.h)

add_library(quest STATIC
        lib/quest/book/BookRows.cpp
        lib/quest/ddl/CreateTable.cpp
)
target_sources(quest PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(quest PUBLIC cxx_std_23)
target_include_directories(quest PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(quest PUBLIC model connect tools)

strict_build_mode(quest)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
