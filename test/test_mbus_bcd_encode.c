#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>

#include "mbus_master/mbus_protocol.h"

/* Signed form used before the unsigned rewrite; reference for every value except INT_MIN. */
static void ref_encode(unsigned char *out, size_t n, int value)
{
    int v0, v1, v2, x1, x2;
    size_t i;

    v2 = (value < 0) ? -value : value;
    for (i = 0; i < n; i++) {
        v0 = v2;
        v1 = v0 / 10;
        v2 = v1 / 10;
        x1 = v0 - v1 * 10;
        x2 = v1 - v2 * 10;
        out[n - 1 - i] = (unsigned char)((x2 << 4) | x1);
    }
    if (value < 0) {
        out[n - 1] |= 0xF0;
    }
}

int main(void)
{
    static const struct {
        int value;
        unsigned char bcd[4];
    } known[] = {
        {0,        {0x00, 0x00, 0x00, 0x00}},
        {30205471, {0x30, 0x20, 0x54, 0x71}},
        {99999999, {0x99, 0x99, 0x99, 0x99}},
        {-1,       {0x00, 0x00, 0x00, 0xF1}},
        {INT_MIN,  {0x47, 0x48, 0x36, 0xF8}},   /* magnitude 2147483648, now defined */
    };
    unsigned char out[4];
    unsigned char ref[4];
    long long v;
    size_t i;

    for (i = 0u; i < sizeof(known) / sizeof(known[0]); ++i) {
        assert(mbus_data_bcd_encode(out, sizeof(out), known[i].value) == 0);
        assert(memcmp(out, known[i].bcd, sizeof(out)) == 0);
    }

    for (v = -120000000LL; v <= 120000000LL; v += 9973LL) {
        assert(mbus_data_bcd_encode(out, sizeof(out), (int)v) == 0);
        ref_encode(ref, sizeof(ref), (int)v);
        assert(memcmp(out, ref, sizeof(out)) == 0);
    }
    assert(mbus_data_bcd_encode(out, sizeof(out), INT_MAX) == 0);
    ref_encode(ref, sizeof(ref), INT_MAX);
    assert(memcmp(out, ref, sizeof(out)) == 0);

    assert(mbus_data_bcd_encode(NULL, sizeof(out), 1) == -1);
    assert(mbus_data_bcd_encode(out, 0u, 1) == -1);
    return 0;
}
