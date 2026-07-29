# mantis/src/util/CMakeLists.txt

# collect all .cpp files in the util directory
file(GLOB UTIL_SOURCES *.cpp)

# compile all utilities into their own library
add_library(mantis_util STATIC ${UTIL_SOURCES}
        util.cpp)


target_include_directories(mantis_util
        PUBLIC ${PROJECT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

# util dependencies
# compile_file.cpp drives the whole compilation pipeline and calls directly into all of these, so they must all be
# declared here rather than relying on other libraries' dependency chains to place them correctly on the final link
# line by accident. This does create a link-time cycle (e.g. mantis_parser -> mantis_util -> mantis_parser), but
# that's expected and fine for static libraries: CMake resolves such cycles by repeating libraries on the link line
# as needed.
target_link_libraries(mantis_util PUBLIC mantis_code_emission mantis_semantic mantis_parser mantis_tac mantis_asm)
