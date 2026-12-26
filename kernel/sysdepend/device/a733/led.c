/* led.c — Orange Pi 4 Pro の緑の LED（PB6、1 で点灯）。シリアルがないときに進み具合を見る
 *
 *   番地の出典: 配布 Debian のデバイスツリー（status_led = pio の bank 1・pin 6・active high）と
 *   linux-orangepi（orange-pi-6.6-sun60iw2）の bsp/drivers/pinctrl（sun60iw2: HW_TYPE_4 / 10）
 *     バンクの先頭 = 0x0200_0000 + 0x80 + バンク番号 * 0x80、機能の選択 +0x00（4 ビット/ピン、1 = 出力）、データ +0x10
 *   点滅の決まり（段階の回数など）は独自のもの。実機では未確認。
 */
#include <stdint.h>
#include <board_hw.h>
#include <rv_priv.h>
#include "led.h"

#define PB_BASE     (BOARD_PIO_BASE + 0x80UL + 1UL * 0x80UL)
#define PB_CFG0     (*(volatile uint32_t *)(RV_IO(PB_BASE) + 0x00))
#define PB_DATA     (*(volatile uint32_t *)(RV_IO(PB_BASE) + 0x10))
#define LED_PIN     6

static void delay_ms(unsigned ms)
{
    uint64_t start, now;
    const uint64_t ticks = (uint64_t)ms * (BOARD_TIMER_HZ / 1000UL);

    asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(start));
    do {
        asm volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(now));
    } while (now - start < ticks);
}

static void led_set(int on)
{
    uint32_t v = PB_DATA;
    v = on ? (v | (1u << LED_PIN)) : (v & ~(1u << LED_PIN));
    PB_DATA = v;
    asm volatile("dsb sy" ::: "memory");
}

void a733_led_init(void)
{
    uint32_t v;

    led_set(1);                     /* reset.S で点けたまま。カーネルに入った目印 */
    v = PB_CFG0;
    v &= ~(0xFu << (LED_PIN * 4));
    v |= (0x1u << (LED_PIN * 4));
    PB_CFG0 = v;
    asm volatile("dsb sy" ::: "memory");
}

void a733_led_set(int on)
{
    led_set(on);
}

void a733_led_on(void)
{
    led_set(1);
}

void a733_led_stage(int n)
{
    int i;

    led_set(0);
    delay_ms(3000);
    for (i = 0; i < n; i++) {          /* 目で数えられる速さ（1 秒点灯・1 秒消灯） */
        led_set(1);
        delay_ms(1000);
        led_set(0);
        delay_ms(1000);
    }
}

void a733_led_forever(int pass)
{
    const unsigned half = pass ? 2000u : 80u;

    led_set(0);
    delay_ms(2000);
    for (;;) {
        led_set(1);
        delay_ms(half);
        led_set(0);
        delay_ms(half);
    }
}
