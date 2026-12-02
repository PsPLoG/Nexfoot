/* SPDX-License-Identifier: Apache-2.0 */
/* Host tests for apps/.../md400_art.c, built with AddressSanitizer by
 * tools/art_test.py. The firmware source is compiled unchanged; only raw
 * flash is mocked.
 *
 *  1. Random valid bundles (2-5 bit, RLE and LZ, scale 1/2/4, frames) are
 *     drawn over random rectangles, with and without tint, and compared
 *     pixel by pixel with a straightforward reference decoder.
 *  2. Corrupted bundles are uploaded; anything the store accepts must draw
 *     every slot without a memory error.
 *  3. Undersized or misaligned workspaces are refused. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "md400_art.h"

/* ---- raw flash mock: only the two artwork banks exist ------------------ */
static uint8_t flash[MD400_ART_BANK * 2];

static int in_range(uint32_t address, uint32_t count)
{
    return address >= MD400_ART_BASE && address - MD400_ART_BASE <= sizeof(flash) &&
           count <= sizeof(flash) - (address - MD400_ART_BASE);
}
int norflash_read(void *device, void *data, uint32_t count, uint32_t address)
{
    (void)device;
    if (!in_range(address, count)) return -1;
    memcpy(data, flash + (address - MD400_ART_BASE), count);
    return (int)count;
}
int norflash_write(void *device, const void *data, uint32_t count, uint32_t address)
{
    const uint8_t *p = data;
    uint32_t i;
    (void)device;
    if (!in_range(address, count)) return -1;
    for (i = 0; i < count; i++) flash[address - MD400_ART_BASE + i] &= p[i];
    return (int)count;
}
int norflash_ioctl(void *device, uint32_t cmd, uint32_t address)
{
    (void)device;
    if (cmd != 200 || address % 4096 || !in_range(address, 4096)) return -1;
    memset(flash + (address - MD400_ART_BASE), 0xff, 4096);
    return 0;
}

/* ---- deterministic random ---------------------------------------------- */
static uint32_t rng = 0x12345678u;
static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
static uint32_t pick(uint32_t n) { return n ? rnd() % n : 0; }

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
    if (failures < 20) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* ---- bundle generation with a reference copy of the packed indices ----- */
#define MAX_PACKED (320 * 176 * 5 / 8 + 1)
#define MAX_FRAMES 4

typedef struct {
    uint16_t width, height, scale, frames, bits, lz;
    uint8_t palette[64];
    uint8_t *packed[MAX_FRAMES];
    uint32_t packed_size;
} ref_asset_t;

static ref_asset_t refs[MD400_ART_SLOTS];
static uint32_t bundle_cap = MD400_ART_CAPACITY; /* lowered to fit an old 8 KB bank */
static int literal_heavy; /* long literal runs: bundles above 8 KB */
static uint8_t bundle[MD400_ART_CAPACITY + 64];

static uint16_t slot_width(int slot) { return slot == MD400_ART_BANNER ? 124 : slot == MD400_ART_BACKGROUND ? 320 : 80; }

/* Emit one compressed frame as a valid token stream; returns its length or
 * 0 when it would not fit. The reference packed bytes are produced alongside. */
static uint32_t encode_frame(uint8_t *out, uint32_t room, uint8_t *packed, uint32_t size, int lz)
{
    uint32_t produced = 0, at = 0, n, i, d;
    while (produced < size) {
        uint32_t left = size - produced, kind = literal_heavy ? 9 : pick(10);
        if (lz && produced >= 3 && kind < 4) {                  /* back-reference */
            n = 3 + pick(32);
            if (n > left) n = left;
            if (n < 3) goto literal;
            d = 1 + pick(produced < 512 ? produced : 512);
            if (at + 2 > room) return 0;
            out[at++] = (uint8_t)(192 | (((d - 1) >> 8) << 5) | (n - 3));
            out[at++] = (uint8_t)(d - 1);
            for (i = 0; i < n; i++, produced++) packed[produced] = packed[produced - d];
        } else if (kind < 8) {                                   /* repeat */
            uint32_t max = lz ? 66 : 128, min = lz ? 3 : 1;
            n = min + pick(max - min + 1);
            if (n > left) n = left;
            if (n < min) goto literal;
            if (at + 2 > room) return 0;
            out[at++] = (uint8_t)(lz ? 128 + (n - 3) : 127 + n);
            out[at] = (uint8_t)rnd();
            for (i = 0; i < n; i++) packed[produced++] = out[at];
            at++;
        } else {
literal:
            n = 1 + pick(left < (literal_heavy ? 128u : 8u) ? left : (literal_heavy ? 128u : 8u));
            if (at + 1 + n > room) return 0;
            out[at++] = (uint8_t)(n - 1);
            for (i = 0; i < n; i++) packed[produced++] = out[at++] = (uint8_t)rnd();
        }
    }
    return at;
}

static uint32_t fnv(const uint8_t *p, uint32_t n)
{
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static int upload(const uint8_t *data, uint32_t length, uint32_t hash)
{
    uint32_t off;
    if (!md400_art_begin((uint16_t)length)) return 0;
    for (off = 0; off < length; off += 42) {
        uint16_t n = (uint16_t)(length - off > 42 ? 42 : length - off);
        if (!md400_art_write((uint16_t)off, data + off, n)) return 0;
    }
    return md400_art_commit(hash);
}

/* Build a random valid bundle in `bundle`; returns its length or 0. */
static uint32_t make_bundle(void)
{
    static const uint8_t scales[3] = {1, 2, 4};
    uint32_t at = MD400_ART_DIRECTORY, f, n;
    int slot;
    memset(bundle, 0, MD400_ART_DIRECTORY);
    for (slot = 0; slot < MD400_ART_SLOTS; slot++) {
        ref_asset_t *r = &refs[slot];
        uint32_t start = at;
        uint16_t drawn;
        r->frames = 0;
        if (pick(3) == 0) continue;                              /* slot left empty */
        r->scale = scales[pick(3)];
        if (slot == MD400_ART_BANNER) drawn = 28;
        else if (slot == MD400_ART_BACKGROUND && pick(2)) drawn = 176;
        else drawn = 148;
        if (drawn % r->scale) r->scale = 2;
        if (drawn % r->scale) r->scale = 1;
        r->width = slot_width(slot) / r->scale;
        r->height = drawn / r->scale;
        r->bits = 2 + pick(4);
        r->lz = pick(2);
        r->frames = slot == MD400_ART_BANNER ? 1 + pick(MAX_FRAMES) : 1;
        r->packed_size = ((uint32_t)r->width * r->height * r->bits + 7) / 8;
        for (n = 0; n < (2u << r->bits); n++) r->palette[n] = (uint8_t)rnd();
        if (at + 4 + (2u << r->bits) > bundle_cap) { r->frames = 0; continue; }
        bundle[at++] = (uint8_t)r->width;
        bundle[at++] = (uint8_t)((r->width >> 8) | ((r->bits == 4 && !r->lz && pick(2) ? 0 : r->bits) << 4) |
                                 (r->lz ? 0x80 : 0));
        bundle[at++] = (uint8_t)r->height;
        bundle[at++] = (uint8_t)r->frames;
        memcpy(bundle + at, r->palette, 2u << r->bits);
        at += 2u << r->bits;
        for (f = 0; f < r->frames; f++) {
            uint32_t length;
            if (at + 3 > bundle_cap) break;
            bundle[at] = (uint8_t)(1 + pick(20));
            length = encode_frame(bundle + at + 3, bundle_cap - at - 3, r->packed[f],
                                  r->packed_size, r->lz);
            if (!length) break;
            bundle[at + 1] = (uint8_t)length;
            bundle[at + 2] = (uint8_t)(length >> 8);
            at += 3 + length;
        }
        if (f != r->frames) {                                    /* did not fit: drop slot */
            at = start;
            r->frames = 0;
            continue;
        }
        bundle[slot * 4] = (uint8_t)start;
        bundle[slot * 4 + 1] = (uint8_t)(start >> 8);
        bundle[slot * 4 + 2] = (uint8_t)(at - start);
        bundle[slot * 4 + 3] = (uint8_t)((at - start) >> 8);
    }
    return at;
}

/* ---- drawing and the reference ----------------------------------------- */
static uint16_t fb[176][320];
static uint8_t hits[176][320];
typedef struct { uint16_t w, h; } rect_t;

static void sink(void *context, const uint8_t *data, uint16_t row, uint16_t column, uint16_t pixels)
{
    const rect_t *r = context;
    uint16_t i;
    CHECK(row < r->h && column + pixels <= r->w, "span outside rect row=%u col=%u n=%u", row, column, pixels);
    if (row >= r->h || column + pixels > r->w) return;
    for (i = 0; i < pixels; i++) {
        fb[row][column + i] = (uint16_t)(data[i * 2] << 8 | data[i * 2 + 1]);
        hits[row][column + i]++;
    }
}

static uint16_t tinted(uint16_t source, int32_t tint)
{
    uint16_t t = (uint16_t)tint, r, g, b;
    if (tint == MD400_ART_NO_TINT) return source;
    r = (uint16_t)(((source >> 11) * 3 + (t >> 11) + 2) >> 2);
    g = (uint16_t)((((source >> 5) & 63) * 3 + ((t >> 5) & 63) + 2) >> 2);
    b = (uint16_t)(((source & 31) * 3 + (t & 31) + 2) >> 2);
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint16_t reference(const ref_asset_t *r, int frame, int x, int y, int32_t tint)
{
    uint32_t index = (uint32_t)(y / r->scale) * r->width + x / r->scale, bit = index * r->bits, value = 0, i;
    for (i = 0; i < r->bits; i++, bit++)
        value = value << 1 | ((r->packed[frame][bit >> 3] >> (7 - (bit & 7))) & 1);
    return tinted((uint16_t)(r->palette[value * 2] << 8 | r->palette[value * 2 + 1]), tint);
}

static uint32_t workspace_words[(1536 + 8) / 4]; /* 4-byte aligned like the firmware's */
#define workspace_mem ((uint8_t *)workspace_words)

static void draw_and_compare(int slot)
{
    const ref_asset_t *r = &refs[slot];
    uint16_t sw = slot_width(slot), sh = r->height * r->scale;
    uint16_t left = (uint16_t)pick(sw), top = (uint16_t)pick(sh);
    rect_t rect = {(uint16_t)(1 + pick(sw - left)), (uint16_t)(1 + pick(sh - top))};
    int frame = (int)pick(r->frames), x, y;
    int32_t tint = pick(3) ? MD400_ART_NO_TINT : (int32_t)(rnd() & 0xffff);
    uint8_t *workspace = workspace_mem;
    memset(hits, 0, sizeof(hits));
    CHECK(md400_art_draw((uint8_t)slot, (uint8_t)frame, left, top, rect.w, rect.h, tint,
                         workspace, 1536, sink, &rect),
          "draw refused slot=%d", slot);
    for (y = 0; y < rect.h; y++) {
        for (x = 0; x < rect.w; x++) {
            uint16_t want = reference(r, frame, left + x, top + y, tint);
            CHECK(hits[y][x] == 1, "slot %d pixel %d,%d drawn %u times", slot, x, y, hits[y][x]);
            CHECK(fb[y][x] == want, "slot %d frame %d bits %u lz %u scale %u px %d,%d got %04x want %04x",
                  slot, frame, r->bits, r->lz, r->scale, left + x, top + y, fb[y][x], want);
            if (failures >= 20) return;
        }
    }
}


/* ---- migration from the two 8 KB banks used before 1.0.57 -------------- */
static void old_bank(uint32_t offset, uint32_t length, uint32_t generation)
{
    uint8_t *h = flash + offset;
    uint32_t hash = fnv(bundle, length), i;
    memset(h, 0xff, MD400_ART_OLD_BANK);
    memcpy(h + 16, bundle, length);
    for (i = 0; i < 4; i++) {
        h[i] = (uint8_t)(0x31545241u >> (8 * i));
        h[4 + i] = (uint8_t)(generation >> (8 * i));
        h[12 + i] = (uint8_t)(hash >> (8 * i));
    }
    h[8] = (uint8_t)length; h[9] = (uint8_t)(length >> 8); h[10] = h[11] = 0;
}

static uint32_t snapshot_bundle(uint8_t *copy)
{
    uint32_t length;
    bundle_cap = MD400_ART_OLD_BANK - 16;
    length = make_bundle();
    bundle_cap = MD400_ART_CAPACITY;
    memcpy(copy, bundle, length);
    return length;
}

static void check_active(const uint8_t *want, uint32_t length, const char *name)
{
    uint8_t got[64];
    uint32_t off;
    CHECK(md400_art_size() == length, "%s: size %u want %u", name, md400_art_size(), length);
    for (off = 0; off < length && failures < 20; off += sizeof(got)) {
        uint16_t n = (uint16_t)(length - off > sizeof(got) ? sizeof(got) : length - off);
        CHECK(md400_art_read((uint16_t)off, got, n) && !memcmp(got, want + off, n), "%s: data at %u", name, off);
    }
}

static void migration_tests(void)
{
    static uint8_t a[MD400_ART_CAPACITY], b[MD400_ART_CAPACITY];
    uint32_t la = snapshot_bundle(a), lb = snapshot_bundle(b), lc, i;
    static const uint8_t erased[16] = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
                                       0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};

    memset(flash, 0xff, sizeof(flash));                    /* newer image in the second bank */
    memcpy(bundle, a, la); old_bank(0, la, 5);
    memcpy(bundle, b, lb); old_bank(MD400_ART_OLD_BANK, lb, 6);
    md400_art_init();
    check_active(b, lb, "second newer");
    CHECK(!memcmp(flash + MD400_ART_OLD_BANK, erased, 16), "old second header not erased");
    md400_art_init();                                      /* idempotent */
    check_active(b, lb, "second newer, reboot");

    memset(flash, 0xff, sizeof(flash));                    /* newer image already first */
    memcpy(bundle, a, la); old_bank(0, la, 9);
    memcpy(bundle, b, lb); old_bank(MD400_ART_OLD_BANK, lb, 8);
    md400_art_init();
    check_active(a, la, "first newer");
    CHECK(!memcmp(flash + MD400_ART_OLD_BANK, erased, 16), "stale second header kept");

    memset(flash, 0xff, sizeof(flash));                    /* only the second bank */
    memcpy(bundle, b, lb); old_bank(MD400_ART_OLD_BANK, lb, 1);
    md400_art_init();
    check_active(b, lb, "second only");

    memset(flash, 0xff, sizeof(flash));                    /* corrupted second bank */
    memcpy(bundle, a, la); old_bank(0, la, 1);
    memcpy(bundle, b, lb); old_bank(MD400_ART_OLD_BANK, lb, 2);
    flash[MD400_ART_OLD_BANK + 40] ^= 0x55;
    md400_art_init();
    check_active(a, la, "second corrupt");

    /* A large single-bank upload spans the old second bank: never migrate it. */
    literal_heavy = 1;
    for (i = 0; i < 40; i++) {
        lc = make_bundle();
        if (lc > MD400_ART_OLD_BANK) break;
    }
    literal_heavy = 0;
    if (lc > MD400_ART_OLD_BANK) {
        memcpy(b, bundle, lc);
        CHECK(upload(bundle, lc, fnv(bundle, lc)), "large upload rejected");
        md400_art_init();
        check_active(b, lc, "large single bank");
    } else {
        CHECK(0, "no bundle above 8 KB generated");
    }
}

int main(int argc, char **argv)
{
    int valid = argc > 1 ? atoi(argv[1]) : 300, fuzz = argc > 2 ? atoi(argv[2]) : 3000;
    int i, slot, k, accepted = 0, draws = 0;
    for (slot = 0; slot < MD400_ART_SLOTS; slot++)
        for (k = 0; k < MAX_FRAMES; k++) refs[slot].packed[k] = malloc(MAX_PACKED);

    /* 1. valid bundles against the reference */
    for (i = 0; i < valid && failures < 20; i++) {
        uint32_t length = make_bundle();
        CHECK(upload(bundle, length, fnv(bundle, length)), "valid bundle %d rejected", i);
        CHECK(!upload(bundle, length, fnv(bundle, length) ^ 1), "bad checksum accepted");
        CHECK(upload(bundle, length, fnv(bundle, length)), "re-upload %d rejected", i);
        for (slot = 0; slot < MD400_ART_SLOTS; slot++) {
            CHECK(md400_art_present((uint8_t)slot) == (refs[slot].frames != 0), "presence slot %d", slot);
            for (k = 0; refs[slot].frames && k < 4; k++, draws++) draw_and_compare(slot);
        }
        if (refs[MD400_ART_BANNER].frames)
            CHECK(md400_art_frame(MD400_ART_BANNER, rnd()) < refs[MD400_ART_BANNER].frames, "frame index");
    }

    /* 3. workspace limits (last bundle still active) */
    for (slot = 0; slot < MD400_ART_SLOTS; slot++) {
        rect_t rect = {1, 1};
        if (!refs[slot].frames) continue;
        CHECK(!md400_art_draw((uint8_t)slot, 0, 0, 0, 1, 1, MD400_ART_NO_TINT,
                              workspace_mem + 1, 1500, sink, &rect), "misaligned workspace accepted");
        CHECK(!md400_art_draw((uint8_t)slot, 0, 0, 0, 1, 1, MD400_ART_NO_TINT,
                              workspace_mem, 64, sink, &rect), "tiny workspace accepted");
    }

    /* 2. corrupted bundles: whatever is accepted must draw safely */
    for (i = 0; i < fuzz && failures < 20; i++) {
        uint32_t length = make_bundle(), flips = 1 + pick(8), j;
        for (j = 0; j < flips; j++) bundle[pick(length)] ^= (uint8_t)(1u << pick(8));
        if (pick(4) == 0 && length > MD400_ART_DIRECTORY) length -= 1 + pick(length - MD400_ART_DIRECTORY);
        if (!upload(bundle, length, fnv(bundle, length))) continue;
        accepted++;
        for (slot = 0; slot < MD400_ART_SLOTS; slot++) {
            rect_t rect = {slot_width(slot), 28};
            if (!md400_art_present((uint8_t)slot)) continue;
            md400_art_frame((uint8_t)slot, rnd());
            md400_art_draw((uint8_t)slot, 0, 0, 0, rect.w, rect.h, (int32_t)(rnd() & 0xffff),
                           workspace_mem, 1536, sink, &rect);
        }
    }

    migration_tests();

    printf("art_test: %d valid bundles, %d region draws, %d corrupted uploads (%d accepted): %s\n",
           valid, draws, fuzz, accepted, failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
