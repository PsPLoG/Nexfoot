/* Host unit test for gt1000_proto.c.
 *
 *   cc -std=c99 -Wall -Wextra -Werror \
 *      -I apps/spp_and_le/examples/trans_data \
 *      tests/firmware/gt1000_proto_test.c \
 *      apps/spp_and_le/examples/trans_data/gt1000_proto.c -o /tmp/gt1000_test
 *   /tmp/gt1000_test
 */
#include <stdio.h>
#include <string.h>
#include "gt1000_proto.h"
#include "md400_ble_codec.h"

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static void test_dt1_editor_mode_matches_capture(void)
{
    /* Captured from the official editor enabling parameter streaming. */
    static const uint8_t expected[] = {
        0xF0, 0x41, 0x10, 0x00, 0x00, 0x00, 0x4F, 0x12,
        0x7F, 0x00, 0x00, 0x01, 0x01, 0x7F, 0xF7,
    };
    uint8_t out[32];
    uint8_t one = 1;
    uint8_t len = gt1000_build_dt1(0x10, GT1000_ADDR_EDITOR_MODE, &one, 1,
                                   out, sizeof(out));

    CHECK(len == sizeof(expected));
    CHECK(memcmp(out, expected, sizeof(expected)) == 0);
}

static void test_rq1_layout(void)
{
    uint8_t out[GT1000_RQ1_LEN];
    uint8_t len = gt1000_build_rq1(0x10, 0x10001200UL, 1, out, sizeof(out));

    CHECK(len == GT1000_RQ1_LEN);
    CHECK(out[7] == GT1000_CMD_RQ1);
    CHECK(out[8] == 0x10 && out[9] == 0x00 && out[10] == 0x12 && out[11] == 0x00);
    CHECK(out[12] == 0 && out[13] == 0 && out[14] == 0 && out[15] == 1);
    /* 10+12+1 = 0x23 -> 0x80 - 0x23 = 0x5D */
    CHECK(out[16] == 0x5D);
    CHECK(out[17] == 0xF7);
    CHECK(gt1000_build_rq1(0x10, 0, 1, out, GT1000_RQ1_LEN - 1) == 0);
}

static void test_dt1_parse_and_checksum(void)
{
    uint8_t msg[32];
    uint8_t data[2] = {0x01, 0x05};
    const uint8_t *payload = 0;
    uint32_t addr = 0;
    uint8_t n = 0;
    uint8_t len = gt1000_build_dt1(0x10, 0x10001D00UL, data, 2, msg, sizeof(msg));

    CHECK(gt1000_parse_dt1(msg, len, &addr, &payload, &n));
    CHECK(addr == 0x10001D00UL);
    CHECK(n == 2 && payload[0] == 1 && payload[1] == 5);

    msg[12] = 0x00; /* template value replaced -> checksum stale */
    CHECK(!gt1000_parse_dt1(msg, len, 0, 0, 0));
    CHECK(gt1000_fix_dt1_checksum(msg, len));
    CHECK(gt1000_parse_dt1(msg, len, 0, 0, 0));

    /* Non-GT SysEx is left untouched. */
    {
        uint8_t other[] = {0xF0, 0x7D, 0x01, 0x02, 0xF7};
        CHECK(!gt1000_fix_dt1_checksum(other, sizeof(other)));
        CHECK(other[3] == 0x02);
    }
}

static void test_identity_reply(void)
{
    static const uint8_t reply[] = {
        0xF0, 0x7E, 0x11, 0x06, 0x02, 0x41, 0x4F, 0x03, 0x00, 0x00,
        0x00, 0x01, 0x00, 0x00, 0xF7,
    };
    static const uint8_t other[] = {
        0xF0, 0x7E, 0x10, 0x06, 0x02, 0x41, 0x30, 0x03, 0x00, 0x00, 0xF7,
    };
    uint8_t dev = 0;

    CHECK(gt1000_parse_identity_reply(reply, sizeof(reply), &dev));
    CHECK(dev == 0x11);
    CHECK(!gt1000_parse_identity_reply(other, sizeof(other), &dev));
}

static void test_value_scaling(void)
{
    uint8_t i;
    uint8_t tone = 0xff;
    uint8_t sw = 0xff;

    for (i = 0; i < gt1000_param_count(); i++) {
        const gt1000_param_t *p = gt1000_param_get(i);
        CHECK(p != 0);
        CHECK(strlen(p->name) <= 7);
        CHECK(p->raw_min < p->raw_max);
        CHECK(((p->addr >> 24) & 0x80) == 0 && ((p->addr >> 16) & 0x80) == 0 &&
              ((p->addr >> 8) & 0x80) == 0 && (p->addr & 0x80) == 0);
        CHECK(gt1000_value_from_midi(i, 0) == p->raw_min);
        CHECK(gt1000_value_from_midi(i, 127) == p->raw_max);
        CHECK(gt1000_midi_from_value(i, p->raw_min) == 0);
        CHECK(gt1000_midi_from_value(i, p->raw_max) == 127);
        if (!strcmp(p->name, "DS1 TON")) {
            tone = i;
        }
        if (!strcmp(p->name, "REV SW")) {
            sw = i;
        }
    }
    CHECK(tone != 0xff && gt1000_value_from_midi(tone, 64) == 64);
    CHECK(sw != 0xff && gt1000_value_from_midi(sw, 63) == 0);
    CHECK(gt1000_value_from_midi(sw, 64) == 1);
    CHECK(gt1000_param_get(gt1000_param_count()) == 0);
    CHECK(gt1000_param_count() <= GT1000_PARAM_MAX);
}

static void test_rx_assembler(void)
{
    gt1000_rx_t rx;
    uint8_t msg[32];
    uint8_t value = 1;
    uint8_t len = gt1000_build_dt1(0x10, 0x10007400UL, &value, 1, msg, sizeof(msg));
    uint8_t i;
    uint8_t got = 0;

    gt1000_rx_reset(&rx);
    CHECK(gt1000_rx_feed(&rx, 0xB0) == 0);
    CHECK(gt1000_rx_feed(&rx, 0x07) == 0);
    for (i = 0; i < len; i++) {
        if (i == 3) {
            CHECK(gt1000_rx_feed(&rx, 0xF8) == 0); /* clock inside SysEx */
        }
        got = gt1000_rx_feed(&rx, msg[i]);
    }
    CHECK(got == len);
    CHECK(memcmp(rx.buf, msg, len) == 0);

    /* Oversize SysEx is dropped, the next one still parses. */
    CHECK(gt1000_rx_feed(&rx, 0xF0) == 0);
    for (i = 0; i < GT1000_RX_MAX + 4; i++) {
        CHECK(gt1000_rx_feed(&rx, 0x01) == 0);
    }
    CHECK(gt1000_rx_feed(&rx, 0xF7) == 0);
    for (i = 0; i < len; i++) {
        got = gt1000_rx_feed(&rx, msg[i]);
    }
    CHECK(got == len);
}

static void test_linear_address(void)
{
    CHECK(gt1000_addr_linear(0x10001D07UL) - gt1000_addr_linear(0x10001D00UL) == 7);
    /* 7-bit carry: 0x1000117F + 1 == 0x10001200 */
    CHECK(gt1000_addr_linear(0x10001200UL) - gt1000_addr_linear(0x1000117FUL) == 1);
}

static uint8_t param_index(const char *name)
{
    uint8_t i;

    for (i = 0; i < gt1000_param_count(); i++) {
        if (!strcmp(gt1000_param_name(i), name)) {
            return i;
        }
    }
    return 0xff;
}

static void test_block_types(void)
{
    uint8_t ds1 = param_index("DS1 DRV");
    uint8_t amp = param_index("AMP1 SW");
    uint8_t fx2 = param_index("FX2 SW");
    uint8_t ns = param_index("NS1 SW");
    uint8_t dly = param_index("DLY1 FB");

    CHECK(ds1 != 0xff && amp != 0xff && fx2 != 0xff && ns != 0xff && dly != 0xff);
    CHECK(gt1000_type_addr(ds1) == 0x10001301UL);
    CHECK(gt1000_type_addr(amp) == 0x10001501UL);
    CHECK(gt1000_type_addr(fx2) == 0x10003E01UL);
    /* Raw values, not BTS display order: raw 35 is SD-1, raw 36 is DS-1. */
    CHECK(!strcmp(gt1000_type_name(ds1, 13), "BLUES OD"));
    CHECK(!strcmp(gt1000_type_name(ds1, 35), "SD-1"));
    CHECK(gt1000_type_name(ds1, 37) == 0);
    CHECK(!strcmp(gt1000_type_name(amp, 23), "X-ULTRA"));
    CHECK(gt1000_type_addr(ns) == 0 && !strcmp(gt1000_type_name(ns, 0), "NOISE SUP"));
    CHECK(gt1000_type_addr(dly) == 0 && !strcmp(gt1000_type_name(dly, 0), "DELAY"));
}

static void test_value_format(void)
{
    char out[8];

    CHECK(gt1000_format_value(param_index("DS1 DRV"), 85, out) == 2 && !strcmp(out, "85"));
    CHECK(gt1000_format_value(param_index("DS1 TON"), 64, out) && !strcmp(out, "0"));
    CHECK(gt1000_format_value(param_index("DS1 TON"), 114, out) && !strcmp(out, "+50"));
    CHECK(gt1000_format_value(param_index("DS1 TON"), 14, out) && !strcmp(out, "-50"));
    CHECK(gt1000_format_value(param_index("REV TM"), 26, out) && !strcmp(out, "2.6s"));
    CHECK(gt1000_format_value(param_index("REV TM"), 1, out) && !strcmp(out, "0.1s"));
    CHECK(gt1000_format_value(param_index("REV TM"), 100, out) && !strcmp(out, "10.0s"));
    CHECK(gt1000_format_value(param_index("AMP GN"), 120, out) && !strcmp(out, "120"));
    CHECK(gt1000_format_value(param_index("DS1 SW"), 1, out) && !strcmp(out, "ON"));
    CHECK(gt1000_value_fraction(param_index("DS1 TON"), 64, 100) == 50);
    CHECK(gt1000_value_fraction(param_index("REV TM"), 100, 64) == 64);
    CHECK(gt1000_value_fraction(param_index("REV TM"), 1, 64) == 0);
}

static void test_ble_type_request_at_default_mtu(void)
{
    uint8_t rq1[GT1000_RQ1_LEN], decoded[GT1000_RQ1_LEN], packet[20];
    uint8_t tx_sysex = 0;
    uint16_t consumed, position = 0, received = 0, size;
    md400_ble_decoder_t rx = {0};

    CHECK(gt1000_build_rq1(0x10, 0x10001301UL, 1, rq1, sizeof(rq1)) == sizeof(rq1));
    size = md400_ble_encode_fragment(rq1, sizeof(rq1), packet, sizeof(packet),
                                     &tx_sysex, &consumed);
    CHECK(size == 19 && tx_sysex && consumed == sizeof(rq1) - 1);
    received = md400_ble_decode(&rx, packet, size, decoded, sizeof(decoded));
    position += consumed;
    size = md400_ble_encode_fragment(rq1 + position, sizeof(rq1) - position,
                                     packet, sizeof(packet), &tx_sysex, &consumed);
    CHECK(size == 3 && !tx_sysex && consumed == 1 && packet[2] == 0xf7);
    received += md400_ble_decode(&rx, packet, size, decoded + received,
                                  sizeof(decoded) - received);
    CHECK(received == sizeof(rq1) && !rx.sysex);
    CHECK(!memcmp(decoded, rq1, sizeof(rq1)));
}

static void test_midiport_type_replies(void)
{
    /* Replies captured through Nexfoot -> MIDIPORT -> GT-1000 DIN. */
    const uint8_t identity[] = {0xf0,0x7e,0x10,0x06,0x02,0x41,0x4f,0x03,
                                0,0,2,0,0,0,0xf7};
    const uint8_t block[] = {0xf0,0x41,0x10,0,0,0,0x4f,0x12,0x10,0,0x13,0,
                             0,4,0x29,0x43,0x32,0x40,0,0,0x32,0x49,0xf7};
    const uint8_t *data;
    uint32_t addr;
    uint8_t dev, size;

    CHECK(gt1000_parse_identity_reply(identity, sizeof(identity), &dev) && dev == 0x10);
    CHECK(gt1000_parse_dt1(block, sizeof(block), &addr, &data, &size));
    CHECK(addr == 0x10001300UL && size == 9 && data[1] == 4);
    CHECK(!strcmp(gt1000_type_name(param_index("DS1 SW"), 4), "NATURAL OD"));
}

int main(void)
{
    test_ble_type_request_at_default_mtu();
    test_midiport_type_replies();
    test_block_types();
    test_value_format();
    test_dt1_editor_mode_matches_capture();
    test_rq1_layout();
    test_dt1_parse_and_checksum();
    test_identity_reply();
    test_value_scaling();
    test_rx_assembler();
    test_linear_address();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("gt1000_proto: all tests passed\n");
    return 0;
}
