/* SPDX-License-Identifier: Apache-2.0 */
#include "md400_art.h"
#include <stddef.h>
#include <stdlib.h>

extern int norflash_read(void *, void *, uint32_t, uint32_t);
extern int norflash_write(void *, const void *, uint32_t, uint32_t);
extern int norflash_ioctl(void *, uint32_t, uint32_t);

/* One bank fills the reserved area. Header: magic, generation, little-endian length, reserved, FNV-1a.
 * Magic is written last. Bundle: six contiguous {offset,size} LE16 pairs,
 * then assets. Asset: width in low 12 bits (LE16), height, frame count,
 * then 2^bits RGB565 BE entries. Width bits 12-14 encode bits/index (zero
 * means legacy 4-bit), bit 15 selects the back-reference codec. Frames:
 * 30ms ticks, length LE16, compressed indices packed MSB first. */
#define ART_HEADER 16
#define ART_MAGIC 0x31545241u
#define ART_SECTOR 4096u
#define ART_WINDOW 512u

typedef struct {
    uint16_t offset, length;
    uint8_t height;
} art_slot_t;
typedef struct {
    uint32_t base, generation;
    uint16_t length;
    art_slot_t slots[MD400_ART_SLOTS];
} art_bank_t;

/* Heap, not .bss: on BD19 every static byte pushes .data_code (RAM code the
 * chip needs to wake from BLE sniff sleep) towards NVRAM_LIMIT. */
static art_bank_t *banks;
static volatile uint8_t active = 2;
static uint8_t staging = 2;
static uint16_t expected, received;

static uint16_t word(const uint8_t *p) { return p[0] | ((uint16_t)p[1] << 8); }
static uint32_t dword(const uint8_t *p) { return word(p) | ((uint32_t)word(p + 2) << 16); }
static void put32(uint8_t *p, uint32_t n)
{
    uint8_t i;
    for (i = 0; i < 4; i++, n >>= 8) p[i] = (uint8_t)n;
}
#ifdef _MSC_VER
#define art_irq_disable() do { } while (0) /* display emulator */
#define art_irq_enable() do { } while (0)
#else
extern void local_irq_disable(void);
extern void local_irq_enable(void);
#define art_irq_disable() local_irq_disable()
#define art_irq_enable() local_irq_enable()
#endif

/* Every read is at most 48 bytes and runs with interrupts off. A raw read
 * switches the flash out of execute mode; if a BLE controller interrupt or
 * task preempts it and runs flash-resident code, the whole chip stalls and
 * the watchdog resets it. The SDK driver skips its mutex with IRQs off. */
static int read_at(uint32_t at, void *buf, uint16_t length)
{
    uint8_t *p = buf;
    uint16_t n;
    int ok = 1;

    while (ok && length) {
        n = length > 48 ? 48 : length;
        art_irq_disable();
        ok = norflash_read(0, p, n, at) == n;
        art_irq_enable();
        p += n;
        at += n;
        length -= n;
    }
    return ok;
}
static int write_at(uint32_t at, const void *buf, uint16_t length)
{
    return norflash_write(0, buf, length, at) == length;
}
static uint16_t slot_width(uint8_t slot)
{
    return slot == MD400_ART_BANNER ? 124 : slot == MD400_ART_BACKGROUND ? 320 : 80;
}
static uint8_t slot_height(uint8_t slot) { return slot == MD400_ART_BANNER ? 28 : 148; }
static uint8_t index_bits(const uint8_t *h)
{
    uint8_t bits = (h[1] >> 4) & 7;
    return bits ? bits : 4;
}
static uint16_t image_width(const uint8_t *h) { return word(h) & 0x0fffu; }
static uint16_t packed_size(uint16_t w, uint8_t h, uint8_t bits)
{
    return (uint16_t)(((uint32_t)w * h * bits + 7) / 8);
}

typedef struct {
    uint32_t at;
    uint16_t remaining;
    uint8_t data[48];
    uint8_t pos, end;
} art_reader_t;

static int read_byte(art_reader_t *r)
{
    if (r->pos == r->end) {
        uint8_t n = r->remaining > sizeof(r->data) ? sizeof(r->data) : (uint8_t)r->remaining;
        if (!n || !read_at(r->at, r->data, n)) return -1;
        r->at += n;
        r->remaining -= n;
        r->pos = 0;
        r->end = n;
    }
    return r->data[r->pos++];
}

static int skip_bytes(art_reader_t *r, uint16_t n)
{
    uint8_t buffered = r->end - r->pos;
    if (n <= buffered) {
        r->pos += (uint8_t)n;
        return 1;
    }
    n -= buffered;
    r->pos = r->end;
    if (n > r->remaining) return 0;
    r->at += n;
    r->remaining -= n;
    return 1;
}

/* Same decoder validates staged data and streams visible pixels. Bytes before
 * emit_from are only counted (or kept as LZ history), never emitted, so a
 * region low on the screen does not pay for unpacking every row above it. */
static int unpack(art_reader_t *r, uint32_t at, uint16_t length, uint16_t packed,
                  uint16_t emit_from, uint16_t output_limit, uint8_t lz, uint8_t *history,
                  void (*emit)(void *, uint8_t), void *context)
{
#define reader (*r)
    uint16_t produced = 0, distance;
    int control, value = 0, count, backref, repeat;

    reader.at = at;
    reader.remaining = length;
    reader.pos = reader.end = 0;
    while (reader.remaining || reader.pos != reader.end) {
        control = read_byte(&reader);
        if (control < 0) return 0;
        backref = lz && control >= 192;
        repeat = control >= 128 && !backref;
        count = backref ? (control & 31) + 3 : lz && repeat ? (control & 63) + 3 : (control & 127) + 1;
        if (produced + count > packed) return 0;
        distance = 0;
        if (repeat || backref) {
            value = read_byte(&reader);
            if (value < 0) return 0;
            if (backref) {
                distance = 1 + ((control & 32) << 3) + value;
                if (distance > produced) return 0;
            }
            /* Validation only needs the encoded tokens and their output lengths. */
            if (!emit) {
                produced += count;
                continue;
            }
        }
        if (!history && produced + count <= emit_from) {
            if (!repeat && !skip_bytes(&reader, (uint16_t)count)) return 0;
            produced += count;
            continue;
        }
        if (produced + count > output_limit) count = output_limit - produced;
        while (count--) {
            if (backref) {
                value = history[(produced - distance) & (ART_WINDOW - 1)];
            } else if (!repeat) {
                value = read_byte(&reader);
                if (value < 0) return 0;
            }
            if (history) history[produced & (ART_WINDOW - 1)] = (uint8_t)value;
            if (produced >= emit_from) emit(context, (uint8_t)value);
            produced++;
        }
        if (emit && produced == output_limit && output_limit < packed) return 1;
    }
    return produced == packed;
#undef reader
}

static int validate_asset(uint8_t slot, uint32_t at, uint16_t length, uint8_t *height)
{
    uint8_t h[4], f[3], scale, i, bits;
    uint16_t w, limit = slot_width(slot), size, packed, header, drawn_height;
    art_reader_t reader; /* validation runs at boot or upload, never mid-draw */
    if (length < sizeof(h) || !read_at(at, h, sizeof(h))) return 0;
    w = image_width(h);
    bits = index_bits(h);
    if (bits < 2 || bits > 5) return 0;
    header = 4 + (2u << bits);
    if (length < header) return 0;
    if (!w || !h[2] || limit % w) return 0;
    scale = (uint8_t)(limit / w);
    drawn_height = (uint16_t)h[2] * scale;
    if ((scale != 1 && scale != 2 && scale != 4) ||
        (drawn_height != slot_height(slot) &&
         !(slot == MD400_ART_BACKGROUND && drawn_height == 176)) ||
        !h[3] || h[3] > (slot == MD400_ART_BANNER ? MD400_ART_MAX_FRAMES : 1)) return 0;
    packed = packed_size(w, h[2], bits);
    at += header;
    length -= header;
    for (i = 0; i < h[3]; i++) {
        if (length < sizeof(f) || !read_at(at, f, sizeof(f))) return 0;
        size = word(f + 1);
        if (!f[0] || size > length - sizeof(f) ||
            !unpack(&reader, at + sizeof(f), size, packed, packed, packed, h[1] & 128,
                    NULL, NULL, NULL)) return 0;
        at += sizeof(f) + size;
        length -= sizeof(f) + size;
    }
    *height = (uint8_t)drawn_height;
    return length == 0;
}

static int bundle_load(art_bank_t *b, uint32_t at, uint16_t length)
{
    uint8_t directory[MD400_ART_DIRECTORY], i;
    uint16_t offset = sizeof(directory);
    if (length < offset || length > MD400_ART_CAPACITY ||
        !read_at(at, directory, sizeof(directory))) return 0;
    for (i = 0; i < MD400_ART_SLOTS; i++) {
        art_slot_t *slot = &b->slots[i];
        slot->offset = word(directory + i * 4);
        slot->length = word(directory + i * 4 + 2);
        if (!slot->length) {
            if (slot->offset) return 0;
            continue;
        }
        if (slot->offset != offset || slot->length > length - offset ||
            !validate_asset(i, at + offset, slot->length, &slot->height)) return 0;
        offset += slot->length;
    }
    if (offset != length) return 0;
    b->base = at;
    b->length = length;
    return 1;
}

static int bundle_hash(uint32_t at, uint16_t length, uint32_t *result)
{
    uint8_t buf[48], i, n;
    uint32_t hash = 2166136261u;
    while (length) {
        n = length > sizeof(buf) ? sizeof(buf) : (uint8_t)length;
        if (!read_at(at, buf, n)) return 0;
        for (i = 0; i < n; i++) hash = (hash ^ buf[i]) * 16777619u;
        at += n;
        length -= n;
    }
    *result = hash;
    return 1;
}

static int banks_ready(void)
{
    if (!banks) banks = calloc(1, sizeof(*banks));
    return banks != NULL; /* No artwork without its bank table. */
}

/* Valid committed bank at `at` holding at most `limit` bundle bytes? */
static int bank_valid(uint32_t at, uint16_t limit, uint8_t *h)
{
    uint16_t length;
    uint32_t hash;
    if (!read_at(at, h, ART_HEADER) || dword(h) != ART_MAGIC) return 0;
    length = word(h + 8);
    return length >= MD400_ART_DIRECTORY && length <= limit &&
           bundle_hash(at + ART_HEADER, length, &hash) && hash == dword(h + 12);
}

/* Firmware before the single bank kept two 8 KB banks; the newer one may be
 * the second. Move it to the front once, header last, then erase the old
 * second header so it can never be mistaken for data again. A power cut in
 * here loses the artwork, never the firmware or presets. */
static void migrate_two_banks(void)
{
    uint8_t first[ART_HEADER], second[ART_HEADER], buf[48];
    uint32_t from = MD400_ART_BASE + MD400_ART_OLD_BANK, to = MD400_ART_BASE, pos, total;
    int have_first = bank_valid(MD400_ART_BASE, MD400_ART_CAPACITY, first);
    uint16_t n;

    if (have_first && word(first + 8) > MD400_ART_OLD_BANK - ART_HEADER) return; /* single-bank data */
    if (!read_at(from, second, 4) || dword(second) != ART_MAGIC) return;
    if (bank_valid(from, MD400_ART_OLD_BANK - ART_HEADER, second) &&
        (!have_first || (int32_t)(dword(second + 4) - dword(first + 4)) > 0)) {
        total = ART_HEADER + word(second + 8);
        if (norflash_ioctl(0, 200, to) || norflash_ioctl(0, 200, to + ART_SECTOR)) return;
        for (pos = ART_HEADER; pos < total; pos += n) {
            n = (uint16_t)(total - pos > sizeof(buf) ? sizeof(buf) : total - pos);
            if (!read_at(from + pos, buf, n) || !write_at(to + pos, buf, n)) return;
        }
        if (!write_at(to + 4, second + 4, ART_HEADER - 4) || !write_at(to, second, 4)) return;
    }
    norflash_ioctl(0, 200, from);
}

void md400_art_init(void)
{
    uint8_t h[ART_HEADER];
    active = 2;
    if (!banks_ready()) return;
    migrate_two_banks();
    if (!bank_valid(MD400_ART_BASE, MD400_ART_CAPACITY, h) ||
        !bundle_load(&banks[0], MD400_ART_BASE + ART_HEADER, word(h + 8))) return;
    banks[0].generation = dword(h + 4);
    active = 0;
}

uint16_t md400_art_size(void) { return active < 2 ? banks[active].length : 0; }

int md400_art_read(uint16_t offset, void *data, uint16_t length)
{
    uint8_t bank = active;
    return bank < 2 && offset <= banks[bank].length && length <= banks[bank].length - offset &&
           read_at(banks[bank].base + offset, data, length);
}

/* One bank: an upload replaces the artwork in place. Drawing stops until a
 * verified commit; an interrupted upload leaves no artwork (presets and
 * firmware are elsewhere), and the next upload simply starts over. */
int md400_art_begin(uint16_t length)
{
    uint32_t at;
    if (!banks_ready() || length < MD400_ART_DIRECTORY || length > MD400_ART_CAPACITY) return 0;
    staging = 2;
    if (active < 2) banks[0].generation++;
    active = 2;
    for (at = 0; at < MD400_ART_BANK; at += ART_SECTOR)
        if (norflash_ioctl(0, 200, MD400_ART_BASE + at)) return 0;
    expected = length;
    received = 0;
    staging = 0;
    return 1;
}

int md400_art_write(uint16_t offset, const uint8_t *data, uint16_t length)
{
    if (staging >= 2 || offset != received || length > expected - received) return 0;
    if (!write_at(MD400_ART_BASE + ART_HEADER + received, data, length)) {
        staging = 2;
        return 0;
    }
    received += length;
    return 1;
}

int md400_art_commit(uint32_t checksum)
{
    uint8_t h[ART_HEADER] = {0};
    uint32_t hash, at = MD400_ART_BASE;
    if (staging >= 2 || received != expected) return 0;
    staging = 2;
    if (!bundle_load(&banks[0], at + ART_HEADER, expected) ||
        !bundle_hash(at + ART_HEADER, expected, &hash) || hash != checksum) return 0;
    put32(h, ART_MAGIC);
    put32(h + 4, banks[0].generation);
    h[8] = (uint8_t)expected;
    h[9] = (uint8_t)(expected >> 8);
    put32(h + 12, hash);
    if (!write_at(at + 4, h + 4, ART_HEADER - 4) || !write_at(at, h, 4)) return 0;
    active = 0;
    return 1;
}

static uint32_t asset(uint8_t slot)
{
    uint8_t bank = active;
    if (bank >= 2 || slot >= MD400_ART_SLOTS || !banks[bank].slots[slot].length) return 0;
    return banks[bank].base + banks[bank].slots[slot].offset;
}

int md400_art_present(uint8_t slot) { return asset(slot) != 0; }

int md400_art_full_background(void)
{
    uint8_t bank = active;
    return bank < 2 && banks[bank].slots[MD400_ART_BACKGROUND].length &&
           banks[bank].slots[MD400_ART_BACKGROUND].height == 176;
}

uint8_t md400_art_frame(uint8_t slot, uint32_t elapsed_ms)
{
    uint32_t at = asset(slot);
    uint16_t total = 0, tick;
    uint8_t count, h[4], f[3], durations[MD400_ART_MAX_FRAMES], i;
    if (!at || !read_at(at, h, sizeof(h))) return 0;
    count = h[3];
    if (count <= 1 || count > sizeof(durations)) return 0;
    at += 4 + (2u << index_bits(h));
    for (i = 0; i < count; i++) {
        if (!read_at(at, f, sizeof(f))) return 0;
        durations[i] = f[0];
        total += f[0];
        at += sizeof(f) + word(f + 1);
    }
    if (!total) return 0;
    tick = (uint16_t)((elapsed_ms / 30u) % total);
    for (i = 0; i < count && tick >= durations[i]; i++) tick -= durations[i];
    return i;
}

typedef struct {
    const uint8_t *palette;
    uint8_t *row;
    md400_art_row_sink sink;
    void *context;
    uint16_t width, height, left, top, right, bottom, sx, sy;
    uint16_t source_left, source_right;
    uint16_t span_pixels, used;
    uint16_t accumulator;
    uint8_t scale, bits, pending, discard;
} art_paint_t;

static void pixel(art_paint_t *p, uint8_t index)
{
    uint16_t x, y, end_x, first_y, end_y;
    if (p->sy == p->height) return; /* Last packed byte can have one padding nibble. */
    first_y = p->sy * p->scale;
    end_y = first_y + p->scale;
    if (p->sx >= p->source_left && p->sx < p->source_right &&
        end_y > p->top && first_y < p->bottom) {
        x = p->sx * p->scale;
        end_x = x + p->scale;
        if (x < p->left) x = p->left;
        if (end_x > p->right) end_x = p->right;
        for (; x < end_x; x++) {
            p->row[p->used * 2] = p->palette[index * 2];
            p->row[p->used * 2 + 1] = p->palette[index * 2 + 1];
            if (++p->used == p->span_pixels || x + 1 == p->right) {
                uint16_t column = x + 1 - p->left - p->used;
                for (y = first_y; y < end_y; y++) {
                    if (y >= p->top && y < p->bottom) {
                        p->sink(p->context, p->row, y - p->top, column, p->used);
                    }
                }
                p->used = 0;
            }
        }
    }
    if (++p->sx != p->width) return;
    p->sx = 0;
    p->sy++;
}

static void pixels(void *context, uint8_t packed)
{
    art_paint_t *p = context;
    p->accumulator = (p->accumulator << 8) | packed;
    p->pending += 8 - p->discard; /* Drop the previous row's bits in the first byte. */
    p->discard = 0;
    while (p->pending >= p->bits) {
        p->pending -= p->bits;
        pixel(p, (p->accumulator >> p->pending) & ((1u << p->bits) - 1));
    }
}

static void tint_palette(uint8_t *palette, uint8_t length, uint16_t tint)
{
    uint8_t i;
    for (i = 0; i < length; i += 2) {
        uint16_t source = ((uint16_t)palette[i] << 8) | palette[i + 1];
        uint16_t r = ((source >> 11) * 3 + (tint >> 11) + 2) >> 2;
        uint16_t g = (((source >> 5) & 63) * 3 + ((tint >> 5) & 63) + 2) >> 2;
        uint16_t b = ((source & 31) * 3 + (tint & 31) + 2) >> 2;
        uint16_t color = (r << 11) | (g << 5) | b;

        palette[i] = color >> 8;
        palette[i + 1] = (uint8_t)color;
    }
}

int md400_art_draw(uint8_t slot, uint8_t frame, uint16_t left, uint16_t top,
                  uint16_t width, uint16_t height, int32_t tint,
                  uint8_t *workspace, uint16_t workspace_bytes,
                  md400_art_row_sink sink, void *context)
{
    /* Decoder state lives in the caller's workspace, not in .bss or on the
     * stack: on BD19 both eat the 128-byte page pool shared with BLE. */
    typedef struct {
        art_paint_t paint;
        art_reader_t reader;
        uint8_t palette[64];
    } art_scratch_t;
    uint32_t at = asset(slot);
    uint8_t h[4], f[3], i, bytes;
    uint8_t *history = NULL;
    uint16_t output_limit, scratch_bytes = (sizeof(art_scratch_t) + 3u) & ~3u;
    uint32_t start_bit;
    art_scratch_t *scratch = (art_scratch_t *)workspace;
#define paint (scratch->paint)
    if (!at || !width || !height || left + width > slot_width(slot) ||
        workspace_bytes < scratch_bytes + 2 || ((uintptr_t)workspace & 3) ||
        !read_at(at, h, sizeof(h)) || frame >= h[3]) return 0;
    workspace += scratch_bytes;
    workspace_bytes -= scratch_bytes;
    paint.width = image_width(h);
    paint.height = h[2];
    paint.scale = (uint8_t)(slot_width(slot) / paint.width);
    if (top + height > (uint16_t)paint.height * paint.scale) return 0;
    paint.bits = index_bits(h);
    bytes = (uint8_t)(2u << paint.bits);
    at += sizeof(h);
    if (!read_at(at, scratch->palette, bytes)) return 0;
    at += bytes;
    for (i = 0;; i++) {
        if (!read_at(at, f, sizeof(f))) return 0;
        at += sizeof(f);
        if (i == frame) break;
        at += word(f + 1);
    }
    if (tint != MD400_ART_NO_TINT) tint_palette(scratch->palette, bytes, (uint16_t)tint);
    paint.palette = scratch->palette;
    if (h[1] & 128) {
        if (workspace_bytes < ART_WINDOW + 2) return 0;
        history = workspace;
        workspace += ART_WINDOW;
        workspace_bytes -= ART_WINDOW;
    }
    if (workspace_bytes < 2) return 0;
    paint.row = workspace;
    paint.span_pixels = workspace_bytes / 2;
    paint.used = 0;
    paint.sink = sink;
    paint.context = context;
    paint.left = left;
    paint.top = top;
    paint.right = left + width;
    paint.bottom = top + height;
    paint.source_left = left / paint.scale;
    paint.source_right = (paint.right + paint.scale - 1) / paint.scale;
    /* Start emitting at the first visible source row; earlier rows are skipped. */
    paint.sx = 0;
    paint.sy = top / paint.scale;
    start_bit = (uint32_t)paint.sy * paint.width * paint.bits;
    paint.discard = (uint8_t)(start_bit & 7);
    paint.accumulator = paint.pending = 0;
    output_limit = packed_size(paint.width, (uint8_t)((paint.bottom + paint.scale - 1) / paint.scale),
                               paint.bits);
    return unpack(&scratch->reader, at, word(f + 1),
                  packed_size(paint.width, paint.height, paint.bits),
                  (uint16_t)(start_bit >> 3), output_limit, h[1] & 128, history, pixels, &paint);
#undef paint
}
