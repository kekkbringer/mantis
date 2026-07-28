# mantis/src/semantic_analyzer/CMakeLists.txt

# collect all .cpp files in the semantic analyzer directory
file(GLOB SEMANTIC_ANALYZER_SOURCES *.cpp)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# compile the semantic analyzer into its own library
add_library(mantis_semantic STATIC ${SEMANTIC_ANALYZER_SOURCES})

# add include paths: both public and internal
target_include_directories(mantis_semantic
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

# semantic analyzer dependencies
target_link_libraries(mantis_semantic PUBLIC mantis_util)
