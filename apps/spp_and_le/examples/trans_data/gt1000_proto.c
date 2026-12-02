/* Nexfoot GT-1000 / GT-1000CORE MIDI protocol helpers. See gt1000_proto.h. */
#include "gt1000_proto.h"

#define SW GT1000_PARAM_FLAG_SWITCH
#define SIGNED GT1000_PARAM_FLAG_SIGNED
#define TENTHS GT1000_PARAM_FLAG_TENTHS

/* Temporary patch parameters. Index order is stored in assignments (data1),
 * so append new entries only at the end. */
static const gt1000_param_t gt1000_params[] = {
    {"CMP SW",  0x10001200UL, 0, 1, SW},
    {"DS1 SW",  0x10001300UL, 0, 1, SW},
    {"DS2 SW",  0x10001400UL, 0, 1, SW},
    {"AMP1 SW", 0x10001500UL, 0, 1, SW},
    {"AMP2 SW", 0x10001600UL, 0, 1, SW},
    {"NS1 SW",  0x10001700UL, 0, 1, SW},
    {"NS2 SW",  0x10001800UL, 0, 1, SW},
    {"EQ1 SW",  0x10001900UL, 0, 1, SW},
    {"EQ2 SW",  0x10001A00UL, 0, 1, SW},
    {"EQ3 SW",  0x10001B00UL, 0, 1, SW},
    {"EQ4 SW",  0x10001C00UL, 0, 1, SW},
    {"DLY1 SW", 0x10001D00UL, 0, 1, SW},
    {"DLY2 SW", 0x10001E00UL, 0, 1, SW},
    {"DLY3 SW", 0x10001F00UL, 0, 1, SW},
    {"DLY4 SW", 0x10002000UL, 0, 1, SW},
    {"MDLY SW", 0x10002100UL, 0, 1, SW},
    {"CHO SW",  0x10002200UL, 0, 1, SW},
    {"FX1 SW",  0x10002300UL, 0, 1, SW},
    {"FX2 SW",  0x10003E00UL, 0, 1, SW},
    {"FX3 SW",  0x10005900UL, 0, 1, SW},
    {"REV SW",  0x10007400UL, 0, 1, SW},
    {"PFX SW",  0x10007500UL, 0, 1, SW},
    {"DS1 SOL", 0x10001307UL, 0, 1, SW},
    {"AMPSOLO", 0x1000150CUL, 0, 1, SW},
    {"CMP LV",  0x10001204UL, 0, 100, 0},
    {"CMP SUS", 0x10001202UL, 0, 100, 0},
    {"DS1 DRV", 0x10001302UL, 0, 120, 0},
    {"DS1 TON", 0x10001303UL, 14, 114, SIGNED},  /* -50..+50 */
    {"DS1 LV",  0x10001304UL, 0, 100, 0},
    {"AMP GN",  0x10001502UL, 0, 120, 0},
    {"AMP LV",  0x10001505UL, 0, 100, 0},
    {"AMP BAS", 0x10001506UL, 0, 100, 0},
    {"AMP MID", 0x10001507UL, 0, 100, 0},
    {"AMP TRB", 0x10001508UL, 0, 100, 0},
    {"AMP PRS", 0x10001509UL, 0, 100, 0},
    {"NS1 THR", 0x10001701UL, 0, 100, 0},
    {"DLY1 FB", 0x10001D05UL, 0, 100, 0},
    {"DLY1 LV", 0x10001D07UL, 0, 120, 0},
    {"MDLY FB", 0x10002106UL, 0, 100, 0},
    {"MDLY LV", 0x10002108UL, 0, 120, 0},
    {"CHO RT",  0x10002202UL, 0, 100, 0},
    {"CHO DP",  0x10002203UL, 0, 100, 0},
    {"CHO LV",  0x10002205UL, 0, 100, 0},
    {"REV TM",  0x1000740AUL, 1, 100, TENTHS},  /* 0.1..10.0 s */
    {"REV LV",  0x1000740CUL, 0, 100, 0},
    {"PFX LV",  0x10007503UL, 0, 100, 0},
};

#undef SW
#undef SIGNED
#undef TENTHS

/* Block TYPE names, indexed by the raw TYPE value at the block's base address
 * + 01h. BOSS Tone Studio lists some types in a different order; these tables
 * follow the wire values. */
static const char *const gt1000_comp_types[] = {
    "BOSS COMP", "X-COMP", "D-COMP", "ORANGE", "STEREO COMP", "X-BASS COMP",
};
static const char *const gt1000_dist_types[] = {
    "MID BOOST", "CLEAN BOOST", "TREBLE BOOST", "CRUNCH", "NATURAL OD",
    "WARM OD", "FAT DS", "LEAD DS", "METAL DS", "OCT FUZZ", "A-DIST", "X-OD",
    "X-DIST", "BLUES OD", "OD-1", "T-SCREAM", "TURBO OD", "DIST", "RAT",
    "GUV DS", "DIST+", "METAL ZONE", "'60S FUZZ", "MUFF FUZZ", "CENTA OD",
    "HM-2", "METAL CORE", "BASS OD", "BASS DS", "BASS MT", "BASS FUZZ",
    "HI BAND DRIVE", "X-BASS OD", "BASS DRV", "BASS DI", "SD-1", "DS-1",
};
static const char *const gt1000_preamp_types[] = {
    "TRANSPARENT", "NATURAL", "BOUTIQUE", "SUPREME", "MAXIMUM", "JUGGERNAUT",
    "X-CRUNCH", "X-HI GAIN", "X-MODDED", "JC-120", "TWIN COMBO",
    "DELUXE COMBO", "TWEED COMBO", "DIAMOND AMP", "BRIT STACK", "RECTI STACK",
    "MATCH COMBO", "BG COMBO", "ORNG STACK", "BGNR UB METAL", "NATURAL BASS",
    "X-DRIVE BASS", "CONCERT", "X-ULTRA", "X-OPTIMA", "X-TITAN",
    "STUDIO BASS", "SILVER TUBE", "CLASSIC BLUE", "SOLID STACK", "FAT TUBE",
    "DARK DRV",
};
static const char *const gt1000_eq_types[] = {
    "PARAMETRIC", "GRAPHIC",
};
static const char *const gt1000_mdly_types[] = {
    "MONO", "PAN", "STEREO1", "STEREO2", "ANALOG", "ANALOG ST", "TAPE",
    "REVERSE", "SHIMMER", "DUAL", "WARP", "TWIST", "SPACE ECHO",
    "TAPE ECHO PX", "BIN DRUM ECHO", "WARM", "GLITCH", "SDE-3000",
    "DD-20 STANDARD", "DD-20 ANALOG",
};
static const char *const gt1000_chorus_types[] = {
    "MONO", "STEREO 1", "STEREO 2", "DUAL",
};
static const char *const gt1000_fx_types[] = {
    "AC GUITAR SIM", "AC RESONANCE", "AUTO WAH", "CHORUS", "CLASSIC-VIBE",
    "COMPRESSOR", "DEFRETTER", "FEEDBACKER", "FLANGER", "HARMONIST",
    "HUMANIZER", "OCTAVE", "OVERTONE", "PAN", "PHASER", "PITCH SHIFTER",
    "RING MOD", "ROTARY", "SITAR SIM", "SLICER", "SLOW GEAR", "SOUND HOLD",
    "S-BEND", "TOUCH WAH", "TREMOLO", "VIBRATO", "CHORUS BASS",
    "DEFRETTER BASS", "FLANGER BASS", "OCTAVE BASS", "SLOW GEAR BASS",
    "TOUCH WAH BASS", "DISTORTION", "MASTERING FX",
};
static const char *const gt1000_reverb_types[] = {
    "HALL1", "HALL2", "PLATE", "ROOM1", "ROOM2", "AMBIENCE", "SPRING",
    "SHIMMER", "DUAL", "TERA ECHO",
};
static const char *const gt1000_pfx_types[] = {
    "PEDAL BEND", "WAH",
};

typedef struct {
    uint8_t block;              /* address byte 2 of the block, e.g. 13h = DS1 */
    const char *const *names;
    uint8_t count;
} gt1000_type_table_t;

#define GT1000_TYPES(list) list, (uint8_t)(sizeof(list) / sizeof(list[0]))
static const gt1000_type_table_t gt1000_type_tables[] = {
    {0x12, GT1000_TYPES(gt1000_comp_types)},
    {0x13, GT1000_TYPES(gt1000_dist_types)},
    {0x14, GT1000_TYPES(gt1000_dist_types)},
    {0x15, GT1000_TYPES(gt1000_preamp_types)},
    {0x16, GT1000_TYPES(gt1000_preamp_types)},
    {0x19, GT1000_TYPES(gt1000_eq_types)},
    {0x1A, GT1000_TYPES(gt1000_eq_types)},
    {0x1B, GT1000_TYPES(gt1000_eq_types)},
    {0x1C, GT1000_TYPES(gt1000_eq_types)},
    {0x21, GT1000_TYPES(gt1000_mdly_types)},
    {0x22, GT1000_TYPES(gt1000_chorus_types)},
    {0x23, GT1000_TYPES(gt1000_fx_types)},
    {0x3E, GT1000_TYPES(gt1000_fx_types)},
    {0x59, GT1000_TYPES(gt1000_fx_types)},
    {0x74, GT1000_TYPES(gt1000_reverb_types)},
    {0x75, GT1000_TYPES(gt1000_pfx_types)},
};
#undef GT1000_TYPES

const uint8_t gt1000_identity_request[GT1000_IDENTITY_REQ_LEN] = {
    0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7,
};

/* F0 41 dev | 00 00 00 4F | cmd */
static const uint8_t gt1000_model_id[4] = {0x00, 0x00, 0x00, 0x4F};

/* The firmware mirrors every parameter in GT1000_PARAM_MAX bytes of RAM. */
typedef char gt1000_params_fit[(sizeof(gt1000_params) / sizeof(gt1000_params[0]) <=
                                GT1000_PARAM_MAX) ? 1 : -1];

uint8_t gt1000_param_count(void)
{
    return (uint8_t)(sizeof(gt1000_params) / sizeof(gt1000_params[0]));
}

const gt1000_param_t *gt1000_param_get(uint8_t index)
{
    return (index < gt1000_param_count()) ? &gt1000_params[index] : 0;
}

const char *gt1000_param_name(uint8_t index)
{
    const gt1000_param_t *param = gt1000_param_get(index);

    return param ? param->name : "GT ?";
}

uint8_t gt1000_param_is_switch(uint8_t index)
{
    const gt1000_param_t *param = gt1000_param_get(index);

    return (param && (param->flags & GT1000_PARAM_FLAG_SWITCH)) ? 1 : 0;
}

uint32_t gt1000_addr_linear(uint32_t wire_addr)
{
    return (((wire_addr >> 24) & 0x7f) << 21) |
           (((wire_addr >> 16) & 0x7f) << 14) |
           (((wire_addr >> 8) & 0x7f) << 7) |
           (wire_addr & 0x7f);
}

uint8_t gt1000_checksum(const uint8_t *data, uint16_t len)
{
    uint16_t i;
    uint8_t sum = 0;

    for (i = 0; i < len; i++) {
        sum = (uint8_t)((sum + data[i]) & 0x7f);
    }
    return (uint8_t)((0x80 - sum) & 0x7f);
}

static uint8_t gt1000_put_header(uint8_t device_id, uint8_t command,
                                 uint8_t *out)
{
    out[0] = 0xF0;
    out[1] = GT1000_ROLAND_ID;
    out[2] = device_id & 0x7f;
    out[3] = gt1000_model_id[0];
    out[4] = gt1000_model_id[1];
    out[5] = gt1000_model_id[2];
    out[6] = gt1000_model_id[3];
    out[7] = command;
    return 8;
}

static void gt1000_put_u28(uint32_t value, uint8_t *out)
{
    out[0] = (value >> 24) & 0x7f;
    out[1] = (value >> 16) & 0x7f;
    out[2] = (value >> 8) & 0x7f;
    out[3] = value & 0x7f;
}

uint8_t gt1000_build_dt1(uint8_t device_id, uint32_t addr,
                         const uint8_t *data, uint8_t data_len,
                         uint8_t *out, uint8_t capacity)
{
    uint8_t n;
    uint8_t i;
    uint16_t total = (uint16_t)GT1000_DT1_OVERHEAD + data_len;

    if (!out || (!data && data_len) || (total > capacity)) {
        return 0;
    }
    n = gt1000_put_header(device_id, GT1000_CMD_DT1, out);
    gt1000_put_u28(addr, &out[n]);
    n += 4;
    for (i = 0; i < data_len; i++) {
        out[n++] = data[i] & 0x7f;
    }
    out[n] = gt1000_checksum(&out[8], (uint16_t)(4 + data_len));
    n++;
    out[n++] = 0xF7;
    return n;
}

uint8_t gt1000_build_rq1(uint8_t device_id, uint32_t addr, uint32_t size,
                         uint8_t *out, uint8_t capacity)
{
    uint8_t n;

    if (!out || (capacity < GT1000_RQ1_LEN)) {
        return 0;
    }
    n = gt1000_put_header(device_id, GT1000_CMD_RQ1, out);
    gt1000_put_u28(addr, &out[n]);
    gt1000_put_u28(size, &out[n + 4]);
    n += 8;
    out[n] = gt1000_checksum(&out[8], 8);
    n++;
    out[n++] = 0xF7;
    return n;
}

uint8_t gt1000_parse_identity_reply(const uint8_t *msg, uint16_t len,
                                    uint8_t *device_id)
{
    /* F0 7E dev 06 02 41 4F 03 ... F7 (family code LSB first) */
    if (!msg || (len < 10) || (msg[0] != 0xF0) || (msg[len - 1] != 0xF7) ||
        (msg[1] != 0x7E) || (msg[3] != 0x06) || (msg[4] != 0x02) ||
        (msg[5] != GT1000_ROLAND_ID) || (msg[6] != 0x4F) ||
        (msg[7] != 0x03)) {
        return 0;
    }
    if (device_id) {
        *device_id = msg[2] & 0x7f;
    }
    return 1;
}

static uint8_t gt1000_is_header(const uint8_t *msg, uint16_t len,
                                uint8_t command)
{
    return msg && (len >= GT1000_DT1_OVERHEAD) && (msg[0] == 0xF0) &&
           (msg[1] == GT1000_ROLAND_ID) && (msg[3] == gt1000_model_id[0]) &&
           (msg[4] == gt1000_model_id[1]) && (msg[5] == gt1000_model_id[2]) &&
           (msg[6] == gt1000_model_id[3]) && (msg[7] == command) &&
           (msg[len - 1] == 0xF7);
}

uint8_t gt1000_parse_dt1(const uint8_t *msg, uint16_t len, uint32_t *addr,
                         const uint8_t **data, uint8_t *data_len)
{
    uint16_t body_len;

    if (!gt1000_is_header(msg, len, GT1000_CMD_DT1)) {
        return 0;
    }
    /* checksum domain: address + data */
    body_len = (uint16_t)(len - 8 - 2);
    if (gt1000_checksum(&msg[8], body_len) != msg[len - 2]) {
        return 0;
    }
    if (addr) {
        *addr = ((uint32_t)msg[8] << 24) | ((uint32_t)msg[9] << 16) |
                ((uint32_t)msg[10] << 8) | (uint32_t)msg[11];
    }
    if (data) {
        *data = &msg[12];
    }
    if (data_len) {
        *data_len = (uint8_t)(body_len - 4);
    }
    return 1;
}

uint8_t gt1000_fix_dt1_checksum(uint8_t *msg, uint16_t len)
{
    if (!gt1000_is_header(msg, len, GT1000_CMD_DT1)) {
        return 0;
    }
    msg[len - 2] = gt1000_checksum(&msg[8], (uint16_t)(len - 10));
    return 1;
}

uint8_t gt1000_value_from_midi(uint8_t index, uint8_t value7)
{
    const gt1000_param_t *param = gt1000_param_get(index);
    uint16_t span;

    if (!param) {
        return 0;
    }
    value7 &= 0x7f;
    if (param->flags & GT1000_PARAM_FLAG_SWITCH) {
        return (value7 >= 64) ? param->raw_max : param->raw_min;
    }
    span = (uint16_t)(param->raw_max - param->raw_min);
    return (uint8_t)(param->raw_min + ((value7 * span + 63) / 127));
}

uint8_t gt1000_midi_from_value(uint8_t index, uint8_t raw)
{
    const gt1000_param_t *param = gt1000_param_get(index);
    uint16_t span;

    if (!param) {
        return 0;
    }
    if (raw <= param->raw_min) {
        return 0;
    }
    if (raw >= param->raw_max) {
        return 127;
    }
    span = (uint16_t)(param->raw_max - param->raw_min);
    return (uint8_t)((((uint16_t)(raw - param->raw_min)) * 127 + (span / 2)) /
                     span);
}

void gt1000_rx_reset(gt1000_rx_t *rx)
{
    if (rx) {
        rx->len = 0;
        rx->active = 0;
        rx->overflow = 0;
    }
}

uint8_t gt1000_rx_feed(gt1000_rx_t *rx, uint8_t byte)
{
    uint8_t len;

    if (!rx || (byte >= 0xF8)) {
        return 0;
    }
    if (byte == 0xF0) {
        rx->len = 0;
        rx->active = 1;
        rx->overflow = 0;
    } else if (!rx->active) {
        return 0;
    } else if ((byte & 0x80) && (byte != 0xF7)) {
        /* Any other status byte aborts the SysEx. */
        gt1000_rx_reset(rx);
        return 0;
    }
    if (rx->len < sizeof(rx->buf)) {
        rx->buf[rx->len++] = byte;
    } else {
        rx->overflow = 1;
    }
    if (byte != 0xF7) {
        return 0;
    }
    len = rx->overflow ? 0 : rx->len;
    rx->active = 0;
    rx->overflow = 0;
    return len;
}

static uint8_t gt1000_param_block(uint8_t index)
{
    const gt1000_param_t *param = gt1000_param_get(index);

    return param ? (uint8_t)((param->addr >> 8) & 0x7f) : 0;
}

static const gt1000_type_table_t *gt1000_type_table(uint8_t index)
{
    uint8_t block = gt1000_param_block(index);
    uint8_t i;

    for (i = 0; i < sizeof(gt1000_type_tables) / sizeof(gt1000_type_tables[0]); i++) {
        if (gt1000_type_tables[i].block == block) {
            return &gt1000_type_tables[i];
        }
    }
    return 0;
}

uint32_t gt1000_type_addr(uint8_t index)
{
    const gt1000_param_t *param = gt1000_param_get(index);

    return (param && gt1000_type_table(index)) ? ((param->addr & 0xFFFFFF00UL) | 0x01UL) : 0;
}

const char *gt1000_type_name(uint8_t index, uint8_t raw)
{
    const gt1000_type_table_t *table = gt1000_type_table(index);
    uint8_t block = gt1000_param_block(index);

    if (table) {
        return (raw < table->count) ? table->names[raw] : 0;
    }
    if ((block == 0x17) || (block == 0x18)) {
        return "NOISE SUP";
    }
    if ((block >= 0x1D) && (block <= 0x20)) {
        return "DELAY";
    }
    return 0;
}

uint8_t gt1000_format_value(uint8_t index, uint8_t raw, char *out)
{
    const gt1000_param_t *param = gt1000_param_get(index);
    uint8_t len = 0;
    int value = raw;
    char digits[4];
    uint8_t n = 0;

    if (!out) {
        return 0;
    }
    if (!param) {
        out[0] = 0;
        return 0;
    }
    if (param->flags & GT1000_PARAM_FLAG_SWITCH) {
        const char *text = (raw == param->raw_max) ? "ON" : "OFF";

        while (text[len]) {
            out[len] = text[len];
            len++;
        }
        out[len] = 0;
        return len;
    }
    if (param->flags & GT1000_PARAM_FLAG_SIGNED) {
        value -= 64;
        if (value > 0) {
            out[len++] = '+';
        } else if (value < 0) {
            out[len++] = '-';
            value = -value;
        }
    }
    if (param->flags & GT1000_PARAM_FLAG_TENTHS) {
        if (value >= 100) {
            out[len++] = (char)('0' + (value / 100) % 10);
        }
        out[len++] = (char)('0' + (value / 10) % 10);
        out[len++] = '.';
        out[len++] = (char)('0' + (value % 10));
        out[len++] = 's';
        out[len] = 0;
        return len;
    }
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && (n < sizeof(digits)));
    while (n) {
        out[len++] = digits[--n];
    }
    out[len] = 0;
    return len;
}

uint8_t gt1000_value_fraction(uint8_t index, uint8_t raw, uint8_t scale)
{
    const gt1000_param_t *param = gt1000_param_get(index);

    if (!param || (param->raw_max <= param->raw_min) || (raw <= param->raw_min)) {
        return 0;
    }
    if (raw >= param->raw_max) {
        return scale;
    }
    return (uint8_t)(((uint16_t)(raw - param->raw_min) * scale +
                      (param->raw_max - param->raw_min) / 2) /
                     (param->raw_max - param->raw_min));
}
