#include "mbus_master/mbus_master.h"

#include <stdio.h>
#include <string.h>

#define TEST_METER_ID 0x30205471u

typedef struct {
    mbus_lib_t ctx;
    uint8_t rx_data[64];
    uint32_t tick_ms;
    uint8_t wait_for_select_ack;
    const uint8_t *response_prelude;
    size_t response_prelude_len;
    uint8_t prelude_resynced;
    uint8_t suppress_valid_response;
    unsigned int send_count;
    unsigned int select_count;
    unsigned int read_count;
} fixture_t;

static fixture_t *s_fixture;

static const uint8_t s_select_prefix[] = {
    0x68u, 0x0Bu, 0x0Bu, 0x68u
};

static const uint8_t s_read_request[] = {
    0x10u, 0x7Bu, 0xFDu, 0x78u, 0x16u
};

/* Minimal valid RSP_UD for secondary ID 30205471 (packed BCD 0x30205471). */
static const uint8_t s_meter_response[] = {
    0x68u, 0x07u, 0x07u, 0x68u,
    0x08u, 0xFDu, 0x72u,
    0x71u, 0x54u, 0x20u, 0x30u,
    0x8Cu, 0x16u
};

static const char s_meter_response_hex[] = "6807076808FD72715420308C16";

static const uint8_t s_bad_second_len[] = {
    0x68u, 0x07u, 0x06u
};

static const uint8_t s_bad_second_start[] = {
    0x68u, 0x07u, 0x07u, 0x67u
};

static const uint8_t s_bad_checksum[] = {
    0x68u, 0x07u, 0x07u, 0x68u,
    0x08u, 0xFDu, 0x72u,
    0x71u, 0x54u, 0x20u, 0x30u,
    0x00u
};

static const uint8_t s_bad_stop[] = {
    0x68u, 0x07u, 0x07u, 0x68u,
    0x08u, 0xFDu, 0x72u,
    0x71u, 0x54u, 0x20u, 0x30u,
    0x8Cu, 0x00u
};

/* Structurally complete but too short to contain the secondary ID field. */
static const uint8_t s_undersized_frame[] = {
    0x68u, 0x03u, 0x03u, 0x68u,
    0x08u, 0xFDu, 0x72u, 0x77u, 0x16u
};

static size_t test_send(const void *data, size_t len) {
    const uint8_t *bytes = (const uint8_t *)data;
    fixture_t *f = s_fixture;

    ++f->send_count;

    if (len >= sizeof(s_select_prefix) &&
        memcmp(bytes, s_select_prefix, sizeof(s_select_prefix)) == 0) {
        static const uint8_t ack = MBUS_ACK;
        ++f->select_count;
        if (f->wait_for_select_ack) {
            (void)mbus_master_input_process(&f->ctx, &ack, sizeof(ack));
        }
    } else if (len == sizeof(s_read_request) &&
               memcmp(bytes, s_read_request, sizeof(s_read_request)) == 0) {
        ++f->read_count;
        if (f->response_prelude != NULL && f->response_prelude_len > 0u) {
            (void)mbus_master_input_process(&f->ctx,
                                            f->response_prelude,
                                            f->response_prelude_len);
            f->prelude_resynced =
                (uint8_t)(f->ctx.master.sub_state == MBUS_MASTER_SUB_STATE_WAIT_FIRST_START &&
                          f->ctx.master.receive_buffer.head == 0u &&
                          f->ctx.master.receive_buffer.tail == 0u &&
                          f->ctx.master.receive_buffer.data[0] == 0u &&
                          f->ctx.master._parser_msg_len == 0u &&
                          f->ctx.master._parser_checksum == 0u);
        }
        if (!f->suppress_valid_response) {
            (void)mbus_master_input_process(&f->ctx,
                                            s_meter_response,
                                            sizeof(s_meter_response));
        }
    }

    return len;
}

static int test_configure_uart(uint32_t baudrate) {
    return (baudrate == MBUS_MASTER_CFG_UART_BAUDRATE) ? 0 : -1;
}

static void test_delay_ms(uint32_t delay_ms) {
    s_fixture->tick_ms += delay_ms;
}

static uint32_t test_get_tick_ms(void) {
    return s_fixture->tick_ms;
}

static const mbus_master_port_t s_port = {
    .send = test_send,
    .configure_uart = test_configure_uart,
    .delay_ms = test_delay_ms,
    .get_tick_ms = test_get_tick_ms,
};

static int run_read_case(const char *name,
                         uint8_t read_type,
                         uint8_t wait_for_select_ack,
                         const uint8_t *response_prelude,
                         size_t response_prelude_len) {
    fixture_t fixture;
    const mbus_master_config_t config = {
        .buf = {
            .rx_data = fixture.rx_data,
            .rx_data_size = sizeof(fixture.rx_data),
        },
        .port = &s_port,
        .baudrate = MBUS_MASTER_CFG_UART_BAUDRATE,
    };
    mbus_master_res_t result;

    memset(&fixture, 0, sizeof(fixture));
    fixture.wait_for_select_ack = wait_for_select_ack;
    fixture.response_prelude = response_prelude;
    fixture.response_prelude_len = response_prelude_len;
    s_fixture = &fixture;

    if (mbus_master_init(&fixture.ctx, &config) != MBUS_MASTER_OK) {
        fprintf(stderr, "%s: init failed\n", name);
        return 1;
    }

    fixture.ctx.master.mbus_id = TEST_METER_ID;
    fixture.ctx.master.read_type = read_type;
    result = mbus_master_read(&fixture.ctx);

    if (result != MBUS_MASTER_OK) {
        fprintf(stderr,
                "%s: read_type=%u result=%d state=%d sub_state=%d tail=%u\n",
                name,
                (unsigned int)read_type,
                (int)result,
                (int)fixture.ctx.master.state,
                (int)fixture.ctx.master.sub_state,
                (unsigned int)fixture.ctx.master.receive_buffer.tail);
        return 1;
    }
    if (fixture.select_count != 1u || fixture.read_count != 1u) {
        fprintf(stderr,
                "%s: read_type=%u unexpected TX sequence select=%u read=%u total=%u\n",
                name,
                (unsigned int)read_type,
                fixture.select_count,
                fixture.read_count,
                fixture.send_count);
        return 1;
    }
    if (response_prelude != NULL && fixture.prelude_resynced == 0u) {
        fprintf(stderr, "%s: rejected frame accumulator was not reset immediately\n", name);
        return 1;
    }
    if (fixture.ctx.master.error.all != 0u) {
        fprintf(stderr, "%s: recovered read retained error bits=0x%08X\n",
                name, (unsigned int)fixture.ctx.master.error.all);
        return 1;
    }
    if (fixture.ctx.master.receive_buffer.tail !=
        (uint16_t)(sizeof(s_meter_response) * 2u)) {
        fprintf(stderr,
                "%s: read_type=%u frame length mismatch tail=%u\n",
                name,
                (unsigned int)read_type,
                (unsigned int)fixture.ctx.master.receive_buffer.tail);
        return 1;
    }
    if (memcmp(fixture.ctx.master.receive_buffer.data,
               s_meter_response_hex,
               sizeof(s_meter_response_hex) - 1u) != 0) {
        fprintf(stderr, "%s: recovered buffer does not contain only the valid frame\n", name);
        return 1;
    }
    if (fixture.ctx.master.receive_buffer.data[sizeof(s_meter_response_hex) - 1u] != 0u) {
        fprintf(stderr, "%s: recovered frame is not null-terminated\n", name);
        return 1;
    }

    return 0;
}

/* TERMINAL hata ayrimi: hatta bozuk cerceve GORULDU mu, yoksa cihaz hic
 * konusmadi mi?  Sahada bu ikisi ayni koda dusuyor ve teshis imkansizlasiyordu
 * (30205471: sayac cop enerji alani + eski checksum gonderiyor, firmware
 * "cihaz cevap vermiyor" diye raporluyordu). */
static int run_terminal_case(const char *name,
                             const uint8_t *response_prelude,
                             size_t response_prelude_len,
                             mbus_master_res_t expected,
                             unsigned expect_frame_error_bit) {
    fixture_t fixture;
    const mbus_master_config_t config = {
        .buf = {
            .rx_data = fixture.rx_data,
            .rx_data_size = sizeof(fixture.rx_data),
        },
        .port = &s_port,
        .baudrate = MBUS_MASTER_CFG_UART_BAUDRATE,
    };
    mbus_master_res_t result;

    memset(&fixture, 0, sizeof(fixture));
    fixture.wait_for_select_ack = 1u;
    fixture.response_prelude = response_prelude;
    fixture.response_prelude_len = response_prelude_len;
    fixture.suppress_valid_response = 1u;   /* gecerli cerceve HIC gelmez */
    s_fixture = &fixture;

    if (mbus_master_init(&fixture.ctx, &config) != MBUS_MASTER_OK) {
        fprintf(stderr, "%s: init failed\n", name);
        return 1;
    }
    fixture.ctx.master.mbus_id = TEST_METER_ID;
    fixture.ctx.master.read_type = 0u;
    result = mbus_master_read(&fixture.ctx);

    if (result != expected) {
        fprintf(stderr, "%s: beklenen=%d alinan=%d\n",
                name, (int)expected, (int)result);
        return 1;
    }
    if (fixture.ctx.master.error.frame_error != expect_frame_error_bit) {
        fprintf(stderr, "%s: frame_error biti beklenen=%u alinan=%u\n",
                name, expect_frame_error_bit,
                (unsigned)fixture.ctx.master.error.frame_error);
        return 1;
    }
    return 0;
}

/*
 * Zamanlama sozlesmesi — SND_NKE sonrasi ve komut oncesi bekleme 1000 ms.
 *
 * Bu iki sabit 2026-08-04'te 500 -> 1000 ms yukseltildi (yavas/uzak sayaclarda
 * timeout azalsin diye) ve 2026-08-21'de pin birlestirmesiyle DORT IN233
 * firmware'ine birden gecti.  Deger dusurulurse okuma cevrimi hizlanir ama
 * sahada sessiz timeout'lar geri gelir; bu yuzden degisiklik BILINCLI olmali.
 *
 * Test iki ayri seyi kilitler ve ikisi de gereklidir:
 *   (1) Sabitlerin DEGERI — literal 1000 ile karsilastirilir.  Esik sabitin
 *       kendisinden hesaplansaydi, sabiti degistiren kisi testi de otomatik
 *       "duzeltmis" olurdu ve kapi hicbir sey yakalamazdi.
 *   (2) Beklemenin GERCEKTEN yapildigi — sanal saat (test_delay_ms) uzerinden.
 *       Sabit yerinde durup delay_ms cagrisi kaldirilirsa (1) gecerdi, (2) gecmez.
 */
static int run_timing_contract_case(void) {
    fixture_t fixture;
    const mbus_master_config_t config = {
        .buf = {
            .rx_data = fixture.rx_data,
            .rx_data_size = sizeof(fixture.rx_data),
        },
        .port = &s_port,
        .baudrate = MBUS_MASTER_CFG_UART_BAUDRATE,
    };

    if (MBUS_MASTER_CFG_SND_NKE_TIMEOUT != 1000u) {
        fprintf(stderr,
                "timing-contract: SND_NKE_TIMEOUT beklenen=1000 alinan=%u\n",
                (unsigned)MBUS_MASTER_CFG_SND_NKE_TIMEOUT);
        return 1;
    }
    if (MBUS_MASTER_CFG_COMMAND_SEND_DELAY != 1000u) {
        fprintf(stderr,
                "timing-contract: COMMAND_SEND_DELAY beklenen=1000 alinan=%u\n",
                (unsigned)MBUS_MASTER_CFG_COMMAND_SEND_DELAY);
        return 1;
    }

    memset(&fixture, 0, sizeof(fixture));
    fixture.wait_for_select_ack = 1u;
    s_fixture = &fixture;

    if (mbus_master_init(&fixture.ctx, &config) != MBUS_MASTER_OK) {
        fprintf(stderr, "timing-contract: init failed\n");
        return 1;
    }
    fixture.ctx.master.mbus_id = TEST_METER_ID;
    fixture.ctx.master.read_type = 0u;

    if (mbus_master_read(&fixture.ctx) != MBUS_MASTER_OK) {
        fprintf(stderr, "timing-contract: okuma basarisiz\n");
        return 1;
    }

    /* Iki beklemenin ikisi de sanal saate yansimali (literal 2000). */
    if (fixture.tick_ms < 2000u) {
        fprintf(stderr,
                "timing-contract: sanal saat beklenen>=2000 alinan=%u "
                "(SND_NKE + komut beklemesi gerceklesmedi)\n",
                (unsigned)fixture.tick_ms);
        return 1;
    }
    return 0;
}

int main(void) {
    int failed = 0;

    /* read_type bit 0: 0=wait for SELECT E5, 1=do not wait for SELECT E5. */
    failed += run_read_case("wait-ack", 0u, 1u, NULL, 0u);
    failed += run_read_case("no-ack", 1u, 0u, NULL, 0u);

    failed += run_read_case("resync-second-length", 0u, 1u,
                            s_bad_second_len, sizeof(s_bad_second_len));
    failed += run_read_case("resync-second-start", 0u, 1u,
                            s_bad_second_start, sizeof(s_bad_second_start));
    failed += run_read_case("resync-checksum", 0u, 1u,
                            s_bad_checksum, sizeof(s_bad_checksum));
    failed += run_read_case("resync-stop", 0u, 1u,
                            s_bad_stop, sizeof(s_bad_stop));
    failed += run_read_case("resync-undersized", 0u, 1u,
                            s_undersized_frame, sizeof(s_undersized_frame));

    /* Terminal hata ayrimi (yeni): bozuk cerceve -> FRAME_ERROR,
     * hic cevap yok -> SLAVE_NOT_RESPONDING.  Ikisi ayni koda DUSMEMELI. */
    failed += run_terminal_case("terminal-bad-checksum",
                                s_bad_checksum, sizeof(s_bad_checksum),
                                MBUS_MASTER_ERR_FRAME_ERROR, 1u);
    failed += run_terminal_case("terminal-bad-stop",
                                s_bad_stop, sizeof(s_bad_stop),
                                MBUS_MASTER_ERR_FRAME_ERROR, 1u);
    failed += run_terminal_case("terminal-bad-second-len",
                                s_bad_second_len, sizeof(s_bad_second_len),
                                MBUS_MASTER_ERR_FRAME_ERROR, 1u);
    failed += run_terminal_case("terminal-silence",
                                NULL, 0u,
                                MBUS_MASTER_ERR_SLAVE_NOT_RESPONDING, 0u);

    failed += run_timing_contract_case();

    if (failed != 0) {
        fprintf(stderr, "%d M-Bus read regression case(s) failed\n", failed);
        return 1;
    }

    puts("12/12 M-Bus read regression cases passed");
    return 0;
}
