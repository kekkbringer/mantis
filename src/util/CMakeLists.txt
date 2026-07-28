# mantis/src/util/CMakeLists.txt

# collect all .cpp files in the util directory
file(GLOB UTIL_SOURCES *.cpp)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# compile all utilities into their own library
add_library(mantis_util STATIC ${UTIL_SOURCES}
        util.cpp)


target_include_directories(mantis_util
        PUBLIC ${PROJECT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

# util dependencies
# compile_file.cpp calls directly into the semantic analyzer, so this needs to be a declared dependency (unlike
# mantis_parser/mantis_tac/mantis_asm, which compile_file.cpp also calls into but which already end up correctly
# ordered on the final link line via their own dependency chains back to mantis_util).
target_link_libraries(mantis_util PUBLIC mantis_code_emission mantis_semantic)
