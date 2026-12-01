/* SPDX-License-Identifier: Apache-2.0
 * Nexfoot display emulator.
 *
 * Links the real firmware md400_display.c against host stubs. SPI bytes are
 * decoded as the ST7789 controller would (CASET/RASET/RAMWR) into a 320x176
 * RGB565 framebuffer, which is written out as a BMP. Timers run on a virtual
 * clock, so animations and blink states are reproducible.
 *
 *   sim.exe <out.bmp> <scenario> [ms]      render one scenario
 *   sim.exe --list                         list scenarios
 */
#include <stdarg.h>
#include <stdlib.h>
#include "sim_sdk.h"
#include "md400_display.h"
#include "md400_art.h"
#include "md400_ms32.h"
#include "sim_scenarios.h"

#define SIM_W 320
#define SIM_H 176
#define SIM_X_OFFSET 0
#define SIM_Y_OFFSET 32
#define SIM_PIN_DC IO_PORTB_08
#define SIM_PIN_CS IO_PORTB_05
#define SIM_PIN_LIGHT IO_PORTB_09

static u16 sim_fb[SIM_H][SIM_W];
static int sim_verbose;

/* Mock only the image partition. Other flash addresses are never writable. */
static uint8_t sim_art_flash[MD400_ART_BANK * 2];

int norflash_read(void *device, void *data, uint32_t count, uint32_t address)
{
    (void)device;
    if (address < MD400_ART_BASE || address - MD400_ART_BASE > sizeof(sim_art_flash) ||
        count > sizeof(sim_art_flash) - (address - MD400_ART_BASE)) return -1;
    memcpy(data, sim_art_flash + (address - MD400_ART_BASE), count);
    return (int)count;
}

int norflash_write(void *device, const void *data, uint32_t count, uint32_t address)
{
    const uint8_t *p = data;
    uint32_t i;
    (void)device;
    if (address < MD400_ART_BASE || address - MD400_ART_BASE > sizeof(sim_art_flash) ||
        count > sizeof(sim_art_flash) - (address - MD400_ART_BASE)) return -1;
    for (i = 0; i < count; i++) sim_art_flash[address - MD400_ART_BASE + i] &= p[i];
    return (int)count;
}

int norflash_ioctl(void *device, uint32_t cmd, uint32_t address)
{
    (void)device;
    if (cmd != 200 || address < MD400_ART_BASE || address % 4096 ||
        address - MD400_ART_BASE > sizeof(sim_art_flash) - 4096) return -1;
    memset(sim_art_flash + (address - MD400_ART_BASE), 255, 4096);
    return 0;
}

/* ---- ST7789 ---------------------------------------------------------- */
static struct {
    u8 dc, cs, light;
    u8 cmd;
    u8 param[4];
    u8 nparam;
    u16 xs, xe, ys, ye;
    u16 x, y;
    u8 hi, have_hi;
} lcd = {0, 1, 1};

static void lcd_pixel(u16 color)
{
    int x = (int)lcd.x - SIM_X_OFFSET;
    int y = (int)lcd.y - SIM_Y_OFFSET;

    if ((x >= 0) && (x < SIM_W) && (y >= 0) && (y < SIM_H)) {
        sim_fb[y][x] = color;
    }
    if (lcd.x >= lcd.xe) {
        lcd.x = lcd.xs;
        lcd.y = (lcd.y >= lcd.ye) ? lcd.ys : (u16)(lcd.y + 1);
    } else {
        lcd.x++;
    }
}

static void lcd_byte(u8 b)
{
    if (lcd.cs) {
        return;
    }
    if (!lcd.dc) {
        lcd.cmd = b;
        lcd.nparam = 0;
        lcd.have_hi = 0;
        if (b == 0x2C) {
            lcd.x = lcd.xs;
            lcd.y = lcd.ys;
        }
        return;
    }
    switch (lcd.cmd) {
    case 0x2A:
    case 0x2B:
        if (lcd.nparam < 4) {
            lcd.param[lcd.nparam++] = b;
        }
        if (lcd.nparam == 4) {
            u16 a = (u16)((lcd.param[0] << 8) | lcd.param[1]);
            u16 e = (u16)((lcd.param[2] << 8) | lcd.param[3]);
            if (lcd.cmd == 0x2A) {
                lcd.xs = a;
                lcd.xe = e;
            } else {
                lcd.ys = a;
                lcd.ye = e;
            }
        }
        break;
    case 0x2C:
        if (!lcd.have_hi) {
            lcd.hi = b;
            lcd.have_hi = 1;
        } else {
            lcd.have_hi = 0;
            lcd_pixel((u16)((lcd.hi << 8) | b));
        }
        break;
    default:
        break;
    }
}

static void pin_set(u32 gpio, u32 value)
{
    if (gpio == SIM_PIN_DC) {
        lcd.dc = value ? 1 : 0;
    } else if (gpio == SIM_PIN_CS) {
        lcd.cs = value ? 1 : 0;
        lcd.have_hi = 0;
    } else if (gpio == SIM_PIN_LIGHT) {
        lcd.light = value ? 1 : 0;
    }
}

int gpio_write(u32 gpio, u32 value) { pin_set(gpio, value); return 0; }
int gpio_direction_output(u32 gpio, int value) { pin_set(gpio, (u32)value); return 0; }
int gpio_set_pull_up(u32 gpio, int value) { (void)gpio; (void)value; return 0; }
int gpio_set_pull_down(u32 gpio, int value) { (void)gpio; (void)value; return 0; }
int gpio_set_hd(u32 gpio, int value) { (void)gpio; (void)value; return 0; }
int gpio_set_die(u32 gpio, int value) { (void)gpio; (void)value; return 0; }

int spi_open(int spi) { (void)spi; return 0; }
int spi_send_byte(int spi, u8 byte) { (void)spi; lcd_byte(byte); return 0; }
int spi_dma_send(int spi, const void *buf, u32 len)
{
    const u8 *p = (const u8 *)buf;
    u32 i;

    (void)spi;
    for (i = 0; i < len; i++) {
        lcd_byte(p[i]);
    }
    return (int)len;
}

/* ---- backlight PWM: duty is the dark share (PB9 is active low) ------- */
JL_TIMER_TypeDef sim_timer2;
static int sim_pwm_on;
static u32 sim_pwm_duty;

void timer_pwm_init(JL_TIMER_TypeDef *timer, u32 pwm_io, u32 fre, u32 duty)
{
    (void)timer; (void)pwm_io; (void)fre;
    sim_pwm_on = 1;
    sim_pwm_duty = duty;
}

void set_timer_pwm_duty(JL_TIMER_TypeDef *timer, u32 duty)
{
    (void)timer;
    sim_pwm_duty = duty;
}

int gpio_disable_fun_output_port(u32 gpio)
{
    if (gpio == SIM_PIN_LIGHT) {
        sim_pwm_on = 0;
    }
    return 0;
}

/* ---- virtual clock and timers ---------------------------------------- */
#define SIM_TIMERS 8
static struct {
    void (*func)(void *priv);
    void *priv;
    u32 period, next;
} sim_timer[SIM_TIMERS];
static u32 sim_now;

u16 sys_timer_add(void *priv, void (*func)(void *priv), u32 msec)
{
    int i;

    for (i = 0; i < SIM_TIMERS; i++) {
        if (!sim_timer[i].func) {
            sim_timer[i].func = func;
            sim_timer[i].priv = priv;
            sim_timer[i].period = msec ? msec : 1;
            sim_timer[i].next = sim_now + sim_timer[i].period;
            return (u16)(i + 1);
        }
    }
    return 0;
}

u32 sys_timer_get_ms(void) { return sim_now; }

void sim_run_ms(u32 ms)
{
    u32 end = sim_now + ms;
    int i;

    while (sim_now < end) {
        sim_now++;
        for (i = 0; i < SIM_TIMERS; i++) {
            if (sim_timer[i].func && (sim_now >= sim_timer[i].next)) {
                sim_timer[i].next += sim_timer[i].period;
                sim_timer[i].func(sim_timer[i].priv);
            }
        }
    }
}

void os_time_dly(int ticks) { (void)ticks; }

/* ---- board state the display reads ----------------------------------- */
sim_board_t sim_board = {1, 0, 400};

u32 usb_otg_online(u32 id) { (void)id; return sim_board.usb_online; }
u8 get_charge_online_flag(void) { return sim_board.charging; }
u16 get_vbat_level(void) { return sim_board.vbat_mv10; }
void power_set_soft_poweroff(void) {}

sim_uart_regs sim_uart0 = {0x8000, 0};

/* ---- MS32 coprocessor (encoders) ------------------------------------- */
static md400_ms32_encoder_event_cb_t sim_encoder_cb;
static u8 sim_encoder_pressed[5];

void md400_ms32_set_encoder_event_cb(md400_ms32_encoder_event_cb_t cb) { sim_encoder_cb = cb; }
u8 md400_ms32_get_encoder_pressed(u8 encoder)
{
    return (encoder < 5) ? sim_encoder_pressed[encoder] : 0;
}

void sim_encoder_event(u8 encoder, u8 event, int value)
{
    if (encoder < 5) {
        if (event == MD400_MS32_ENCODER_PRESS) {
            sim_encoder_pressed[encoder] = 1;
        } else if (event == MD400_MS32_ENCODER_RELEASE) {
            sim_encoder_pressed[encoder] = 0;
        }
    }
    if (sim_encoder_cb) {
        sim_encoder_cb(encoder, event, value);
    }
}

/* ---- output ---------------------------------------------------------- */
int sim_printf(const char *fmt, ...)
{
    va_list ap;
    int n = 0;

    if (sim_verbose) {
        va_start(ap, fmt);
        n = vfprintf(stderr, fmt, ap);
        va_end(ap);
    }
    return n;
}

static void put32(FILE *f, u32 v)
{
    fputc((int)(v & 0xff), f);
    fputc((int)((v >> 8) & 0xff), f);
    fputc((int)((v >> 16) & 0xff), f);
    fputc((int)((v >> 24) & 0xff), f);
}

u32 sim_frame_checksum(void)
{
    u32 hash = 2166136261u;
    int x, y;

    for (y = 0; y < SIM_H; y++) {
        for (x = 0; x < SIM_W; x++) {
            hash = (hash ^ sim_fb[y][x]) * 16777619u;
        }
    }
    return hash;
}

static int write_bmp(const char *path)
{
    FILE *f = fopen(path, "wb");
    u32 row = SIM_W * 3;
    u32 size = 54 + row * SIM_H;
    int x, y;

    if (!f) {
        return -1;
    }
    fputc('B', f); fputc('M', f); put32(f, size); put32(f, 0); put32(f, 54);
    put32(f, 40); put32(f, SIM_W); put32(f, SIM_H);
    fputc(1, f); fputc(0, f); fputc(24, f); fputc(0, f);
    put32(f, 0); put32(f, row * SIM_H); put32(f, 2835); put32(f, 2835);
    put32(f, 0); put32(f, 0);
    for (y = SIM_H - 1; y >= 0; y--) {
        for (x = 0; x < SIM_W; x++) {
            /* Backlight: active low GPIO, or PWM whose duty is the dark share. */
            u32 lit = sim_pwm_on ? (10000 - sim_pwm_duty) : (lcd.light ? 0 : 10000);
            u16 c = sim_fb[y][x];
            u8 r = (u8)(((c >> 11) & 0x1f) * 255 / 31 * lit / 10000);
            u8 g = (u8)(((c >> 5) & 0x3f) * 255 / 63 * lit / 10000);
            u8 b = (u8)((c & 0x1f) * 255 / 31 * lit / 10000);
            fputc(b, f); fputc(g, f); fputc(r, f);
        }
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    const sim_scenario_t *s;

    if (argc >= 6 && !strcmp(argv[2], "--studio-frame")) {
        if ((argc != 6 && (argc != 7 || strcmp(argv[6], "--background-off"))) ||
            !sim_studio_frame(argv[3], argv[4], argv[5], argc == 6)) {
            fprintf(stderr, "invalid Image Studio mode, style, or art bundle\n");
            return 2;
        }
        return write_bmp(argv[1]) ? 1 : 0;
    }
    if ((argc >= 2) && !strcmp(argv[1], "--list")) {
        for (s = sim_scenarios; s->name; s++) {
            fprintf(stdout, "%s\t%s\n", s->name, s->description);
        }
        return 0;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: sim <out.bmp> <scenario> [-v] | --list\n");
        return 2;
    }
    sim_verbose = (argc >= 4) && !strcmp(argv[3], "-v");
    for (s = sim_scenarios; s->name; s++) {
        if (!strcmp(s->name, argv[2])) {
            break;
        }
    }
    if (!s->name) {
        fprintf(stderr, "unknown scenario %s\n", argv[2]);
        return 2;
    }
    s->run();
    return write_bmp(argv[1]) ? 1 : 0;
}
