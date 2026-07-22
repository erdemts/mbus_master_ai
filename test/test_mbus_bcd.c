#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#include "mbus_master/mbus_master.h"

int main(void)
{
    static const struct {
        unsigned int decimal;
        unsigned int bcd;
    } valid[] = {
        {0u,        0x00000000u},
        {5u,        0x00000005u},
        {123456u,   0x00123456u},
        {30205471u, 0x30205471u},
        {99999999u, 0x99999999u},
    };
    static const unsigned int invalid[] = {
        100000000u,
        UINT_MAX,
    };
    size_t index;

    for (index = 0u; index < sizeof(valid) / sizeof(valid[0]); ++index) {
        unsigned int result = UINT_MAX;

        assert(mbus_master_dec_to_bcd_checked(valid[index].decimal, &result) ==
               MBUS_MASTER_OK);
        assert(result == valid[index].bcd);
        assert(mbus_master_dec_to_bcd(valid[index].decimal) == valid[index].bcd);
        assert(mbus_master_bcd_to_dec(result) == valid[index].decimal);
#if MBUS_MASTER_CFG_NT750_ENABLED
        assert(dec_to_bcd(valid[index].decimal) == valid[index].bcd);
#endif
    }

    for (index = 0u; index < sizeof(invalid) / sizeof(invalid[0]); ++index) {
        unsigned int result = UINT_MAX;

        assert(mbus_master_dec_to_bcd_checked(invalid[index], &result) ==
               MBUS_MASTER_ERR_INVALID_SLAVE_ID);
        assert(result == 0u);
        assert(mbus_master_dec_to_bcd(invalid[index]) == 0u);
#if MBUS_MASTER_CFG_NT750_ENABLED
        assert(dec_to_bcd(invalid[index]) == 0u);
#endif
    }

    assert(mbus_master_dec_to_bcd_checked(123456u, NULL) ==
           MBUS_MASTER_ERR);
    return 0;
}
