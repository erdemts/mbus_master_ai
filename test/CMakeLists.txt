add_executable(mbus_master_read_tests
    test_mbus_master_read.c
)

target_link_libraries(mbus_master_read_tests PRIVATE mbus_master)
target_compile_options(mbus_master_read_tests PRIVATE -Wall -Wextra -Werror)

add_test(NAME mbus_master_read_tests COMMAND mbus_master_read_tests)
