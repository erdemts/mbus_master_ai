add_executable(mbus_master_read_tests
    test_mbus_master_read.c
)

target_link_libraries(mbus_master_read_tests PRIVATE mbus_master)
target_compile_options(mbus_master_read_tests PRIVATE -Wall -Wextra -Werror)

add_test(NAME mbus_master_read_tests COMMAND mbus_master_read_tests)

add_executable(mbus_bcd_tests
    test_mbus_bcd.c
)

target_link_libraries(mbus_bcd_tests PRIVATE mbus_master)
target_compile_options(mbus_bcd_tests PRIVATE -Wall -Wextra -Werror)

add_test(NAME mbus_bcd_tests COMMAND mbus_bcd_tests)

if(MBUS_MASTER_NT750)
    add_executable(mbus_power_readback_tests
        test_power_readback.c
    )

    target_link_libraries(mbus_power_readback_tests PRIVATE mbus_master)
    target_compile_options(mbus_power_readback_tests PRIVATE -Wall -Wextra -Werror)

    add_test(NAME mbus_power_readback_tests COMMAND mbus_power_readback_tests)
endif()
