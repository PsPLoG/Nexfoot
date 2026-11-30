/* SPDX-License-Identifier: Apache-2.0
 * Host stand-ins for the JieLi SDK calls md400_display.c makes. The display
 * emulator compiles the real firmware display code against these. */
#ifndef NEXFOOT_SIM_SDK_H
#define NEXFOOT_SIM_SDK_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;

#ifdef _MSC_VER
#define __attribute__(x)
#endif

#ifndef BIT
#define BIT(n) (1UL << (n))
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif
#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

/* Firmware feature switches the display reads. */
#ifndef CONFIG_MD400_UART0_RX_TEST_ENABLE
#define CONFIG_MD400_UART0_RX_TEST_ENABLE 0
#endif
#ifndef CONFIG_MD400_GT1000_SYNC_ENABLE
#define CONFIG_MD400_GT1000_SYNC_ENABLE 1
#endif

/* GPIO numbering matches the bd19 SDK (16 pins per group). */
#define IO_GROUP_NUM 16
#define IO_PORTA_00 0
#define IO_PORTB_00 (IO_GROUP_NUM + 0)
#define IO_PORTB_05 (IO_GROUP_NUM + 5)
#define IO_PORTB_06 (IO_GROUP_NUM + 6)
#define IO_PORTB_07 (IO_GROUP_NUM + 7)
#define IO_PORTB_08 (IO_GROUP_NUM + 8)
#define IO_PORTB_09 (IO_GROUP_NUM + 9)

int gpio_write(u32 gpio, u32 value);
int gpio_direction_output(u32 gpio, int value);
int gpio_set_pull_up(u32 gpio, int value);
int gpio_set_pull_down(u32 gpio, int value);
int gpio_set_hd(u32 gpio, int value);
int gpio_set_die(u32 gpio, int value);

enum { SPI0 = 0, SPI1, SPI2 };
int spi_open(int spi);
int spi_send_byte(int spi, u8 byte);
int spi_dma_send(int spi, const void *buf, u32 len);

/* Timer PWM (backlight dimming). */
typedef struct {
    volatile u32 CON, CNT, PRD, PWM;
} JL_TIMER_TypeDef;
extern JL_TIMER_TypeDef sim_timer2;
#define JL_TIMER2 (&sim_timer2)
void timer_pwm_init(JL_TIMER_TypeDef *timer, u32 pwm_io, u32 fre, u32 duty);
void set_timer_pwm_duty(JL_TIMER_TypeDef *timer, u32 duty);
int gpio_disable_fun_output_port(u32 gpio);

u16 sys_timer_add(void *priv, void (*func)(void *priv), u32 msec);
u32 sys_timer_get_ms(void);
void os_time_dly(int ticks);

#define USB0 0
u32 usb_otg_online(u32 id);
u8 get_charge_online_flag(void);
u16 get_vbat_level(void);
void power_set_soft_poweroff(void);

static inline void local_irq_disable(void) {}
static inline void local_irq_enable(void) {}

/* Diagnostic UART used only by the lab pixel capture. */
typedef struct {
    volatile u32 CON0;
    volatile u32 BUF;
} sim_uart_regs;
extern sim_uart_regs sim_uart0;
#define JL_UART0 (&sim_uart0)

int sim_printf(const char *fmt, ...);
#define printf sim_printf

#endif
