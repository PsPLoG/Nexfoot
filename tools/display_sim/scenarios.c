/* SPDX-License-Identifier: Apache-2.0
 * Display scenarios. Each one boots the display, calls the same md400_display_*
 * API the firmware calls from ble_trans.c, then lets the virtual clock run so
 * the refresh timer paints. Add a scenario here for every screen you change. */
#include "sim_scenarios.h"
#include "md400_display.h"
#include "md400_ms32.h"

/* Values from ble_trans.c (MD400_UI_MODE_*, MD400_MIDI_TYPE_*). */
enum { UI_PERFORM = 0, UI_EDIT = 1, UI_PLAY = 2 };
enum { T_CC = 0, T_PC = 1, T_NOTE = 2, T_PITCH = 3, T_PRESSURE = 4,
       T_SYSEX = 5, T_OFF = 6, T_NOTE_OFF = 7, T_CUSTOM = 8, T_GT1000 = 9 };
#define MSG(type, value) MD400_DISPLAY_MSG_PACK(type, value)

static void boot(void)
{
    md400_display_test_init();
    sim_run_ms(1200); /* boot animation is 800 ms */
}

static void perform_roles(void)
{
    md400_display_ui_update_roles(UI_PERFORM, 0, 0, 0, 0,
                                  MD400_DISPLAY_ROLE_ENCODER1,
                                  MD400_DISPLAY_ROLE_ENCODER2,
                                  MD400_DISPLAY_ROLE_ENCODER3,
                                  MD400_DISPLAY_ROLE_ENCODER4);
}

static void s_boot_animation(void)
{
    md400_display_test_init();
    sim_run_ms(400);
}

static void s_perform(void)
{
    int rotate[4] = {MSG(T_CC, 74), MSG(T_CC, 71), MSG(T_PITCH, 0), MSG(T_CC, 11)};
    int press[4] = {MSG(T_CC, 64), MSG(T_PC, 3), MSG(T_NOTE, 60), MSG(T_OFF, 0)};

    boot();
    md400_display_bt_state_update(2);
    md400_display_perform_assignments_update(rotate, press);
    perform_roles();
    md400_display_encoder_update(1, 100, 0);
    md400_display_encoder_update(2, 40, 1);
    md400_display_encoder_update(3, 64, 0);
    md400_display_encoder_update(4, 0, 0);
    sim_run_ms(300);
}

static void s_perform_gt1000(void)
{
    /* Parameter indexes into gt1000_proto.c's table. */
    int rotate[4] = {MSG(T_GT1000, 26), MSG(T_GT1000, 29), MSG(T_GT1000, 36), MSG(T_GT1000, 43)};
    int press[4] = {MSG(T_GT1000, 1), MSG(T_GT1000, 3), MSG(T_GT1000, 11), MSG(T_GT1000, 20)};

    boot();
    md400_display_bt_state_update(2);
    md400_display_perform_assignments_update(rotate, press);
    perform_roles();
    md400_display_encoder_update(1, 90, 0);
    md400_display_encoder_update(2, 55, 0);
    md400_display_encoder_update(3, 20, 0);
    md400_display_encoder_update(4, 127, 0);
    md400_display_card_state_update(0x05); /* DS1 and DLY1 on */
    {
        /* DS1 BLUES OD, AMP1 BRIT STACK, DLY1 (no TYPE), REV HALL2 */
        static const u8 types[4] = {13, 14, 0, 1};
        /* DRIVE 85, GAIN 60, FEEDBACK 30, REV TIME 2.6 s */
        static const u8 values[4] = {85, 60, 30, 26};
        md400_display_card_type_update(types);
        md400_display_card_raw_update(values);
    }
    sim_run_ms(300);
}

static void s_play(void)
{
    boot();
    md400_display_ui_update_roles(UI_PLAY, MSG(T_CC, 74), 100, 0, 0,
                                  MD400_DISPLAY_ROLE_PLAY_MESSAGE,
                                  MD400_DISPLAY_ROLE_PLAY_VALUE,
                                  MD400_DISPLAY_ROLE_PLAY_LABEL,
                                  MD400_DISPLAY_ROLE_NONE);
    md400_display_play_update(MSG(T_CC, 74), 100, "CUTOFF");
    sim_run_ms(300);
}

static void s_edit_message(void)
{
    boot();
    md400_display_ui_update_roles(UI_EDIT, 0, 1, 74,
                                  MD400_DISPLAY_PAGE_SUBJECT_PACK(1, 0, 0),
                                  MD400_DISPLAY_ROLE_EDIT_TYPE,
                                  MD400_DISPLAY_ROLE_EDIT_CHANNEL,
                                  MD400_DISPLAY_ROLE_EDIT_DATA1,
                                  MD400_DISPLAY_ROLE_EDIT_PAGE);
    sim_run_ms(300);
}

static void s_edit_gt1000(void)
{
    boot();
    md400_display_ui_update_roles(UI_EDIT, 7 /* GT-1000 selector */, 1, 26,
                                  MD400_DISPLAY_PAGE_SUBJECT_PACK(1, 0, 0),
                                  MD400_DISPLAY_ROLE_EDIT_TYPE,
                                  MD400_DISPLAY_ROLE_EDIT_CHANNEL,
                                  MD400_DISPLAY_ROLE_EDIT_DATA1,
                                  MD400_DISPLAY_ROLE_EDIT_PAGE);
    sim_run_ms(300);
}

static void s_edit_preset(void)
{
    boot();
    md400_display_ui_update_roles(UI_EDIT, 3, 1, 0, 64,
                                  MD400_DISPLAY_ROLE_PRESET_SLOT,
                                  MD400_DISPLAY_ROLE_BT_TOGGLE,
                                  MD400_DISPLAY_ROLE_PEDAL_MODE,
                                  MD400_DISPLAY_ROLE_PEDAL_CAL);
    sim_run_ms(300);
}

static void s_pedal_mode(void)
{
    int rotate[4] = {MSG(T_GT1000, 27), MSG(T_CC, 7), MSG(T_OFF, 0), MSG(T_GT1000, 43)};
    int press[4] = {MSG(T_GT1000, 1), MSG(T_GT1000, 9), MSG(T_PC, 5), MSG(T_GT1000, 17)};
    u8 color[4] = {0, 1, 2, 3};

    boot();
    md400_display_bt_state_update(2);
    md400_display_perform_assignments_update(rotate, press);
    md400_display_foot_mode_update(1, 0, color);
    perform_roles();
    md400_display_encoder_update(1, 76, 0);
    md400_display_encoder_update(4, 30, 1);
    md400_display_card_state_update(0x09);
    {
        /* DS1 HI BAND DRIVE, EQ3 GRAPHIC, -, FX1 PITCH SHIFTER */
        static const u8 types[4] = {31, 1, 0xff, 15};
        md400_display_card_type_update(types);
    }
    sim_run_ms(300);
}

static void s_daw(void)
{
    static const u8 title[] = "Ableton Live";
    static const u8 status[] = "PLAY";
    static const char *labels[4] = {"Cutoff", "Reso", "Drive", "Mix"};
    static const char *values[4] = {"2.4 kHz", "35 %", "+6 dB", "50 %"};
    u8 i;

    boot();
    md400_display_daw_set_active(1);
    md400_display_daw_set_waiting(0);
    md400_display_daw_set_text(MD400_DISPLAY_DAW_FIELD_TITLE, title, sizeof(title) - 1);
    md400_display_daw_set_text(MD400_DISPLAY_DAW_FIELD_STATUS, status, sizeof(status) - 1);
    for (i = 0; i < 4; i++) {
        md400_display_daw_set_text((u8)(MD400_DISPLAY_DAW_FIELD_LABEL1 + i),
                                   (const u8 *)labels[i], (u8)strlen(labels[i]));
        md400_display_daw_set_text((u8)(MD400_DISPLAY_DAW_FIELD_VALUE1 + i),
                                   (const u8 *)values[i], (u8)strlen(values[i]));
        md400_display_daw_set_card(i, (u8)(30 * i + 20), 0x05b9,
                                   (u8)(MD400_DISPLAY_DAW_FLAG_METER | (i == 2 ? MD400_DISPLAY_DAW_FLAG_LIT : 0)));
    }
    sim_run_ms(500);
}

static void s_low_battery(void)
{
    int rotate[4] = {MSG(T_CC, 74), MSG(T_CC, 71), MSG(T_CC, 73), MSG(T_CC, 72)};
    int press[4] = {MSG(T_OFF, 0), MSG(T_OFF, 0), MSG(T_OFF, 0), MSG(T_OFF, 0)};

    sim_board.usb_online = 0;
    sim_board.vbat_mv10 = 340;
    boot();
    md400_display_bt_state_update(0);
    md400_display_perform_assignments_update(rotate, press);
    perform_roles();
    sim_run_ms(1200);
}

static void theme(u8 c1, u8 c2, u8 c3, u8 c4, u8 bar, u8 bg, u8 style, u8 bright)
{
    md400_theme_t t = {{c1, c2, c3, c4, bar, bg}, style, bright};

    md400_display_theme_set(&t);
}

static void s_theme_page(void)
{
    boot();
    theme(1, 0, 0, 0, 0, 0, MD400_THEME_STYLE_AUTO, 10);
    /* TARGET CARD1, its COLOR = RED (palette 1), STYLE AUTO, LIGHT 100% */
    md400_display_ui_update_roles(UI_EDIT, 0, 1, 0, 10,
                                  MD400_DISPLAY_ROLE_THEME_TARGET,
                                  MD400_DISPLAY_ROLE_THEME_COLOR,
                                  MD400_DISPLAY_ROLE_THEME_STYLE,
                                  MD400_DISPLAY_ROLE_THEME_BRIGHT);
    sim_run_ms(300);
}

static void s_theme_page_top(void)
{
    boot();
    theme(0, 0, 0, 0, 10, 0, MD400_THEME_STYLE_MINIMAL, 6);
    md400_display_ui_update_roles(UI_EDIT, MD400_THEME_TARGET_TOP_BAR, 10,
                                  MD400_THEME_STYLE_MINIMAL, 6,
                                  MD400_DISPLAY_ROLE_THEME_TARGET,
                                  MD400_DISPLAY_ROLE_THEME_COLOR,
                                  MD400_DISPLAY_ROLE_THEME_STYLE,
                                  MD400_DISPLAY_ROLE_THEME_BRIGHT);
    sim_run_ms(300);
}

static void s_theme_colors(void)
{
    theme(11, 7, 13, 3, 10, 0, MD400_THEME_STYLE_AUTO, 10); /* purple cyan pink yellow, navy bar */
    s_perform();
}

static void s_theme_minimal(void)
{
    theme(0, 0, 0, 0, 0, 0, MD400_THEME_STYLE_MINIMAL, 10);
    s_perform();
}

static void s_theme_minimal_gt(void)
{
    theme(0, 0, 0, 0, 0, 0, MD400_THEME_STYLE_MINIMAL, 10);
    s_perform_gt1000();
}

static void s_theme_classic_gt(void)
{
    theme(0, 0, 0, 0, 0, 0, MD400_THEME_STYLE_CLASSIC, 10);
    s_perform_gt1000();
}

static void s_theme_dim(void)
{
    theme(0, 0, 0, 0, 0, 0, MD400_THEME_STYLE_AUTO, 5);
    s_perform_gt1000();
}

static void s_charging(void)
{
    sim_board.charging = 1;
    sim_board.vbat_mv10 = 380;
    s_perform();
    sim_run_ms(1500);
}

static void s_save_check(void)
{
    s_perform();
    md400_display_show_save_check();
    sim_run_ms(100);
}

const sim_scenario_t sim_scenarios[] = {
    {"boot_animation", "Boot animation, 400 ms in", s_boot_animation},
    {"perform", "Perform mode, CC/PB assignments, BLE connected", s_perform},
    {"perform_gt1000", "Perform mode with GT-1000 parameters", s_perform_gt1000},
    {"pedal_mode", "Pedal foot mode, page 1", s_pedal_mode},
    {"play", "Play view: CC 74 = 100 labelled CUTOFF", s_play},
    {"edit_message", "Edit: message page (type/channel/number)", s_edit_message},
    {"edit_gt1000", "Edit: GT-1000 type selected", s_edit_gt1000},
    {"edit_preset", "Edit: preset select page", s_edit_preset},
    {"daw", "DAW view with four cards", s_daw},
    {"low_battery", "Battery 3.40 V, no USB, BLE off", s_low_battery},
    {"charging", "Perform mode while charging", s_charging},
    {"theme_page", "THEME page: card 1 colour RED", s_theme_page},
    {"theme_page_top", "THEME page: top bar NAVY, MINIMAL, 60%", s_theme_page_top},
    {"theme_colors", "Theme: custom card colours and navy top bar", s_theme_colors},
    {"theme_minimal", "Theme: MINIMAL style", s_theme_minimal},
    {"theme_minimal_gt", "Theme: MINIMAL with GT-1000 cards", s_theme_minimal_gt},
    {"theme_classic_gt", "Theme: CLASSIC (GT-1000 cards as value cards)", s_theme_classic_gt},
    {"theme_dim", "Theme: brightness 50%", s_theme_dim},
    {"save_check", "Perform mode with the save check shown", s_save_check},
    {0, 0, 0},
};
