/* SPDX-License-Identifier: Apache-2.0 */
#ifndef MD400_ART_H
#define MD400_ART_H
#include <stdint.h>

#define MD400_ART_BASE 0x7a000u
#define MD400_ART_BANK 16384u /* one bank: the whole 0x7a000 reserved area */
#define MD400_ART_OLD_BANK 8192u /* bank size before 1.0.57, for migration */
#define MD400_ART_CAPACITY (MD400_ART_BANK - 16u)
#define MD400_ART_SLOTS 6
#define MD400_ART_DIRECTORY (MD400_ART_SLOTS * 4)
#define MD400_ART_BANNER 0
#define MD400_ART_BACKGROUND 1
#define MD400_ART_CARD_FIRST 2
#define MD400_ART_MAX_FRAMES 24
#define MD400_ART_NO_TINT (-1)
#define MD400_ART_FORMAT 3

/* All mutations run on app_core. A reader sees only a committed bank. */
void md400_art_init(void);
uint16_t md400_art_size(void);
int md400_art_read(uint16_t offset, void *data, uint16_t length);
int md400_art_begin(uint16_t length);
int md400_art_write(uint16_t offset, const uint8_t *data, uint16_t length);
int md400_art_commit(uint32_t checksum);
int md400_art_present(uint8_t slot);
int md400_art_full_background(void);
uint8_t md400_art_frame(uint8_t slot, uint32_t elapsed_ms);

/* Stream scaled, clipped RGB565 spans in panel byte order. The supplied
 * workspace holds LZ history and the output span. The sink consumes a span
 * synchronously. A tint blends 25% panel color into the artwork palette. */
typedef void (*md400_art_row_sink)(void *, const uint8_t *, uint16_t row,
                                  uint16_t column, uint16_t pixels);
int md400_art_draw(uint8_t slot, uint8_t frame, uint16_t left, uint16_t top,
                  uint16_t width, uint16_t height, int32_t tint,
                  uint8_t *workspace, uint16_t workspace_bytes,
                  md400_art_row_sink sink, void *context);
#endif
