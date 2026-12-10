add_executable(test_kodat_schema test_kodat_schema.cc)
target_link_libraries(test_kodat_schema PRIVATE kodat::schema)
target_compile_options(test_kodat_schema PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Werror)
add_test(NAME test_kodat_schema COMMAND test_kodat_schema)
