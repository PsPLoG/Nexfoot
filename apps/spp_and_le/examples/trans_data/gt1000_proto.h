/* Nexfoot GT-1000 / GT-1000CORE MIDI protocol helpers.
 *
 * Pure C with no SDK dependencies so it can be unit tested on a host. The
 * Roland SysEx format and the parameter addresses below follow the public
 * GT-1000/GT-1000CORE MIDI Implementation document; every address is the
 * 4 x 7-bit wire address written into DT1/RQ1 messages.
 */
#ifndef GT1000_PROTO_H
#define GT1000_PROTO_H

#include <stdint.h>

#define GT1000_ROLAND_ID          0x41
#define GT1000_CMD_RQ1            0x11
#define GT1000_CMD_DT1            0x12
#define GT1000_DEFAULT_DEVICE_ID  0x10

/* Wire addresses used by the sync engine. */
#define GT1000_ADDR_CURRENT_PATCH 0x00000000UL /* INTEGER4x4, DT1 on patch change */
#define GT1000_ADDR_EDITOR_MODE   0x7F000001UL /* 1 = stream parameter changes */
/* Temporary patch name: 16 ASCII characters, space padded. */
#define GT1000_ADDR_PATCH_NAME    0x10000000UL
#define GT1000_PATCH_NAME_LEN     16

#define GT1000_PARAM_FLAG_SWITCH  0x01
#define GT1000_PARAM_FLAG_SIGNED  0x02 /* shown as raw - 64 (e.g. TONE -50..+50) */
#define GT1000_PARAM_FLAG_TENTHS  0x04 /* shown as raw / 10 seconds (REV TIME) */

/* F0 41 dev 00 00 00 4F 12 a3 a2 a1 a0 data... sum F7 */
#define GT1000_DT1_OVERHEAD       14
#define GT1000_RQ1_LEN            18
#define GT1000_IDENTITY_REQ_LEN   6
#define GT1000_RX_MAX             64
/* Upper bound for gt1000_param_count(); sizes the firmware value mirror. */
#define GT1000_PARAM_MAX          48 /* gt1000_proto.c checks the table fits */

typedef struct {
    char name[8];      /* up to 7 display characters + NUL */
    uint32_t addr;     /* wire address, four 7-bit bytes */
    uint8_t raw_min;   /* value byte written on the wire */
    uint8_t raw_max;
    uint8_t flags;
} gt1000_param_t;

typedef struct {
    uint8_t buf[GT1000_RX_MAX];
    uint8_t len;
    uint8_t active;
    uint8_t overflow;
} gt1000_rx_t;

extern const uint8_t gt1000_identity_request[GT1000_IDENTITY_REQ_LEN];

uint8_t gt1000_param_count(void);
const gt1000_param_t *gt1000_param_get(uint8_t index);
const char *gt1000_param_name(uint8_t index);
uint8_t gt1000_param_is_switch(uint8_t index);
/* TYPE of the block a parameter belongs to: its wire address (0 when the
 * block has no TYPE, e.g. NS or DELAY 1-4) and the name of a raw TYPE value.
 * gt1000_type_name returns a fixed label for blocks without a TYPE and 0 for
 * unknown values. */
uint32_t gt1000_type_addr(uint8_t index);
const char *gt1000_type_name(uint8_t index, uint8_t raw);
/* Text of a raw parameter value as the GT-1000 shows it ("50", "+12",
 * "2.6s", "ON"); out needs 8 bytes. Returns the length. */
uint8_t gt1000_format_value(uint8_t index, uint8_t raw, char *out);
/* Position of raw within the parameter's range, 0..scale. */
uint8_t gt1000_value_fraction(uint8_t index, uint8_t raw, uint8_t scale);

/* 7-bit address arithmetic helpers. */
uint32_t gt1000_addr_linear(uint32_t wire_addr);

uint8_t gt1000_checksum(const uint8_t *data, uint16_t len);
uint8_t gt1000_build_dt1(uint8_t device_id, uint32_t addr,
                         const uint8_t *data, uint8_t data_len,
                         uint8_t *out, uint8_t capacity);
uint8_t gt1000_build_rq1(uint8_t device_id, uint32_t addr, uint32_t size,
                         uint8_t *out, uint8_t capacity);

/* Returns 1 for a GT-1000 family Identity Reply and stores its device ID. */
uint8_t gt1000_parse_identity_reply(const uint8_t *msg, uint16_t len,
                                    uint8_t *device_id);
/* Returns 1 for a checksum-valid GT-1000 DT1. data points into msg. */
uint8_t gt1000_parse_dt1(const uint8_t *msg, uint16_t len, uint32_t *addr,
                         const uint8_t **data, uint8_t *data_len);
/* If msg (F0 ... F7) is a GT-1000 DT1, rewrite its checksum byte so a
 * template whose value byte was replaced stays valid. Returns 1 if fixed. */
uint8_t gt1000_fix_dt1_checksum(uint8_t *msg, uint16_t len);

/* 0..127 controller value <-> parameter wire value. */
uint8_t gt1000_value_from_midi(uint8_t index, uint8_t value7);
uint8_t gt1000_midi_from_value(uint8_t index, uint8_t raw);

/* Byte-stream SysEx assembler. Returns the completed message length when
 * byte completes a SysEx that fits GT1000_RX_MAX, otherwise 0. Real-time
 * bytes are ignored and oversize messages are dropped. */
void gt1000_rx_reset(gt1000_rx_t *rx);
uint8_t gt1000_rx_feed(gt1000_rx_t *rx, uint8_t byte);

#endif
