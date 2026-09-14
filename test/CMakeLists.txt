function(mbus_test_warnings target)
    if(MSVC)
        # The public ABI intentionally uses an anonymous struct inside a union.
        target_compile_options(${target} PRIVATE /W4 /WX /wd4201)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

add_executable(mbus_master_read_tests
    test_mbus_master_read.c
)

target_link_libraries(mbus_master_read_tests PRIVATE mbus_master)
mbus_test_warnings(mbus_master_read_tests)

add_test(NAME mbus_master_read_tests COMMAND mbus_master_read_tests)

add_executable(mbus_bcd_tests
    test_mbus_bcd.c
)

target_link_libraries(mbus_bcd_tests PRIVATE mbus_master)
mbus_test_warnings(mbus_bcd_tests)

add_test(NAME mbus_bcd_tests COMMAND mbus_bcd_tests)

if(MBUS_MASTER_NT750)
    add_executable(mbus_power_readback_tests
        test_power_readback.c
    )

    target_link_libraries(mbus_power_readback_tests PRIVATE mbus_master)
    mbus_test_warnings(mbus_power_readback_tests)

    add_test(NAME mbus_power_readback_tests COMMAND mbus_power_readback_tests)

    add_executable(mbus_bcd_encode_tests
        test_mbus_bcd_encode.c
    )

    target_link_libraries(mbus_bcd_encode_tests PRIVATE mbus_master)
    mbus_test_warnings(mbus_bcd_encode_tests)

    add_test(NAME mbus_bcd_encode_tests COMMAND mbus_bcd_encode_tests)
endif()
