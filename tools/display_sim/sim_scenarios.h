/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NEXFOOT_SIM_SCENARIOS_H
#define NEXFOOT_SIM_SCENARIOS_H
#include "sim_sdk.h"

typedef struct {
    const char *name;
    const char *description;
    void (*run)(void);
} sim_scenario_t;

typedef struct {
    u32 usb_online;
    u8 charging;
    u16 vbat_mv10;
} sim_board_t;

extern const sim_scenario_t sim_scenarios[];
extern sim_board_t sim_board;

int sim_studio_frame(const char *mode, const char *style, const char *art, u8 background);
void sim_run_ms(u32 ms);
u32 sim_frame_checksum(void);
void sim_encoder_event(u8 encoder, u8 event, int value);

#endif
