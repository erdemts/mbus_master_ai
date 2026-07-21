#include "mbus_master/mbus_master.h"

#include <stdio.h>
#include <string.h>

#define TEST_METER_ID 0x30205471u

typedef struct {
    mbus_lib_t ctx;
    uint8_t rx_data[64];
    uint32_t tick_ms;
    uint8_t wait_for_select_ack;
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
        (void)mbus_master_input_process(&f->ctx,
                                        s_meter_response,
                                        sizeof(s_meter_response));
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

static int run_read_case(uint8_t read_type, uint8_t wait_for_select_ack) {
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
    s_fixture = &fixture;

    if (mbus_master_init(&fixture.ctx, &config) != MBUS_MASTER_OK) {
        fprintf(stderr, "init failed\n");
        return 1;
    }

    fixture.ctx.master.mbus_id = TEST_METER_ID;
    fixture.ctx.master.read_type = read_type;
    result = mbus_master_read(&fixture.ctx);

    if (result != MBUS_MASTER_OK) {
        fprintf(stderr,
                "read_type=%u result=%d state=%d sub_state=%d tail=%u\n",
                (unsigned int)read_type,
                (int)result,
                (int)fixture.ctx.master.state,
                (int)fixture.ctx.master.sub_state,
                (unsigned int)fixture.ctx.master.receive_buffer.tail);
        return 1;
    }
    if (fixture.select_count != 1u || fixture.read_count != 1u) {
        fprintf(stderr,
                "read_type=%u unexpected TX sequence select=%u read=%u total=%u\n",
                (unsigned int)read_type,
                fixture.select_count,
                fixture.read_count,
                fixture.send_count);
        return 1;
    }
    if (fixture.ctx.master.receive_buffer.tail !=
        (uint16_t)(sizeof(s_meter_response) * 2u)) {
        fprintf(stderr,
                "read_type=%u frame length mismatch tail=%u\n",
                (unsigned int)read_type,
                (unsigned int)fixture.ctx.master.receive_buffer.tail);
        return 1;
    }

    return 0;
}

int main(void) {
    int failed = 0;

    /* read_type bit 0: 0=wait for SELECT E5, 1=do not wait for SELECT E5. */
    failed += run_read_case(0u, 1u);
    failed += run_read_case(1u, 0u);

    if (failed != 0) {
        fprintf(stderr, "%d M-Bus read regression case(s) failed\n", failed);
        return 1;
    }

    puts("2/2 M-Bus read regression cases passed");
    return 0;
}
