#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mbus_master/mbus_master.h"

static const char READY_FRAME[] =
    "682B2B6808007204030201CE25023701000000"
    "04FD0D01000000"
    "02FD0C0005"
    "02FD0E0002"
    "01FD1A01"
    "04FF6D02000000"
    "6A16";

static const char DIFE_PREFIX_FRAME[] =
    "6830306808007204030201CE25023701000000"
    "04FD0D01000000"
    "02FD0C0005"
    "02FD0E0002"
    "820000AABB"
    "01FD1A01"
    "04FF6D02000000"
    "0016";

typedef struct {
    mbus_lib_t *ctx;
    uint32_t tick;
    uint32_t send_count;
    uint32_t snd_nke_count;
    uint8_t ack_set;
    uint8_t ack_select;
    uint8_t send_readback;
    uint8_t response[264];
    size_t response_len;
} fixture_t;

static fixture_t g_fixture;

static int hex_nibble(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

static void set_response(const char *hex)
{
    const size_t length = strlen(hex);
    assert((length & 1u) == 0u);
    assert(length / 2u <= sizeof(g_fixture.response));
    g_fixture.response_len = length / 2u;
    for (size_t index = 0u; index < g_fixture.response_len; ++index) {
        g_fixture.response[index] = (uint8_t)(
            (hex_nibble(hex[index * 2u]) << 4) |
            hex_nibble(hex[index * 2u + 1u]));
    }
}

static void fix_checksum(void)
{
    uint8_t checksum = 0u;
    const size_t checksum_index = g_fixture.response_len - 2u;
    for (size_t index = 4u; index < checksum_index; ++index) {
        checksum = (uint8_t)(checksum + g_fixture.response[index]);
    }
    g_fixture.response[checksum_index] = checksum;
}

static size_t port_send(const void *data, size_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    ++g_fixture.send_count;
    /* SND_NKE kisa cerceve: 10 40 FD 3D 16.  REQ_UD2 de 5 baytlik kisa cerceve
     * ve 0x10 ile basladigi icin C alanina (0x40 = SND_NKE) bakmak SART.
     * Ayri sayilir ki "SND_NKE gonderildi mi" regresyonu sadece toplam send
     * sayisi degisikligiyle gizlenemesin. */
    if (length == 5u && bytes[0] == 0x10u && bytes[1] == 0x40u) {
        ++g_fixture.snd_nke_count;
    }
    if (length > 20u && bytes[0] == 0x68u) {
        if (g_fixture.ack_set) {
            const uint8_t ack = MBUS_ACK;
            (void)mbus_master_input_process(g_fixture.ctx, &ack, 1u);
        }
    } else if (length == 17u && bytes[0] == 0x68u) {
        if (g_fixture.ack_select) {
            const uint8_t ack = MBUS_ACK;
            (void)mbus_master_input_process(g_fixture.ctx, &ack, 1u);
        }
    } else if (length == 5u && bytes[0] == 0x10u &&
               bytes[1] == 0x7Bu && g_fixture.send_readback) {
        (void)mbus_master_input_process(
            g_fixture.ctx, g_fixture.response, g_fixture.response_len);
    }
    return length;
}

static int port_configure(uint32_t baudrate)
{
    (void)baudrate;
    return 0;
}

static void port_delay(uint32_t delay_ms)
{
    g_fixture.tick += delay_ms;
}

static uint32_t port_tick(void)
{
    return g_fixture.tick;
}

static const mbus_master_port_t PORT = {
    port_send, port_configure, port_delay, port_tick
};

static void init_fixture(mbus_lib_t *ctx, uint8_t *rx, size_t rx_size)
{
    static mbus_master_config_t config;
    memset(&g_fixture, 0, sizeof(g_fixture));
    memset(ctx, 0, sizeof(*ctx));
    memset(rx, 0, rx_size);
    config.buf.rx_data = rx;
    config.buf.rx_data_size = rx_size;
    config.port = &PORT;
    config.baudrate = MBUS_BAUDRATE_2400;
    assert(mbus_master_init(ctx, &config) == MBUS_MASTER_OK);
    g_fixture.ctx = ctx;
    g_fixture.ack_set = 1u;
    g_fixture.ack_select = 1u;
    g_fixture.send_readback = 1u;
    set_response(READY_FRAME);
}

static mbus_master_res_t verified_set(
    mbus_lib_t *ctx, mbus_t *nt750, mbus_power_status_t requested,
    mbus_power_status_t *actual)
{
    return nt750_set_mbus_power_status_verified(
        ctx, nt750, 1020304u, 0x25CEu, 0x12345678u, requested, actual);
}

static void test_verified_on_and_legacy_api(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));

    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_OK);
    assert(actual == MBUS_POWER_ON);
    assert(g_fixture.send_count == 5u);
    assert(g_fixture.snd_nke_count == 2u);

    g_fixture.send_count = 0u;
    g_fixture.snd_nke_count = 0u;
    assert(nt750_set_mbus_power_status(
        &ctx, &nt750, 1020304u, 0x25CEu, 0x12345678u,
        MBUS_POWER_OFF) == MBUS_MASTER_OK);
    assert(g_fixture.send_count == 2u);
    assert(g_fixture.snd_nke_count == 1u);
}

static void test_verified_off_and_mismatch(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    g_fixture.response[39] = MBUS_POWER_OFF;
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_OFF, &actual) ==
           MBUS_MASTER_OK);
    assert(actual == MBUS_POWER_OFF);

    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    assert(verified_set(&ctx, &nt750, MBUS_POWER_OFF, &actual) ==
           MBUS_MASTER_ERR_READBACK_MISMATCH);
    assert(actual == MBUS_POWER_ON);
}

static void test_rejects_ack_only_transport_failures(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    g_fixture.ack_set = 0u;
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_E5_NOT_RECEIVED);
    assert(g_fixture.send_count == 2u);
    assert(g_fixture.snd_nke_count == 1u);

    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    g_fixture.send_readback = 0u;
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_SLAVE_NOT_RESPONDING);
    assert(g_fixture.send_count == 5u);
    assert(g_fixture.snd_nke_count == 2u);
}

static void test_rejects_identity_and_power_record_faults(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    g_fixture.response[11] ^= 1u;
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_INVALID_READBACK);

    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    g_fixture.response[38] = 0x1Bu;
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_INVALID_READBACK);

    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    /* Checksum bayti bozulunca cerceve hic parse edilemez.  Bu ARTIK
     * SLAVE_NOT_RESPONDING degil FRAME_ERROR dondurur: "cihaz sustu" ile
     * "cihaz konustu ama veri bozuk" sahada ayri tesihs gerektiriyor. */
    g_fixture.response[g_fixture.response_len - 2u] ^= 1u;
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_FRAME_ERROR);
    assert(ctx.master.error.frame_error == 1u);
}

static void test_dife_record_preserves_original_dif_length(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));

    /*
     * Record before mbusPwr:
     *   DIF=0x82 (two-byte data + DIFE follows), DIFE=0x00,
     *   VIF=0x00, data=0xAA 0xBB.
     * The DIFE byte must not replace the original DIF for length decoding.
     */
    set_response(DIFE_PREFIX_FRAME);
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_OK);
    assert(actual == MBUS_POWER_ON);
}

static void test_rejects_bounded_and_truncated_dife_records(void)
{
    mbus_lib_t ctx;
    mbus_t nt750;
    uint8_t rx[528];
    mbus_power_status_t actual;
    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));

    set_response(DIFE_PREFIX_FRAME);
    g_fixture.response[37] = 0x80u;
    g_fixture.response[38] = 0x80u;
    g_fixture.response[39] = 0x80u;
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_INVALID_READBACK);

    init_fixture(&ctx, rx, sizeof(rx));
    memset(&nt750, 0, sizeof(nt750));
    set_response(DIFE_PREFIX_FRAME);
    g_fixture.response[36] = 0x87u;
    g_fixture.response[37] = 0x00u;
    g_fixture.response[38] = 0x00u;
    g_fixture.response[39] = 0xAAu;
    g_fixture.response[40] = 0xBBu;
    g_fixture.response_len = 43u;
    g_fixture.response[1] = 0x25u;
    g_fixture.response[2] = 0x25u;
    g_fixture.response[41] = 0x00u;
    g_fixture.response[42] = 0x16u;
    fix_checksum();
    assert(verified_set(&ctx, &nt750, MBUS_POWER_ON, &actual) ==
           MBUS_MASTER_ERR_INVALID_READBACK);
}

int main(void)
{
    test_verified_on_and_legacy_api();
    test_verified_off_and_mismatch();
    test_rejects_ack_only_transport_failures();
    test_rejects_identity_and_power_record_faults();
    test_dife_record_preserves_original_dif_length();
    test_rejects_bounded_and_truncated_dife_records();
    puts("power read-back contract: PASS");
    return 0;
}
