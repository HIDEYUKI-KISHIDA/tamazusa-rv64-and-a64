/* kernel/telephony/telephony_usb.c — 通話の状態管理（telephony.c）と、USB シリアル（kernel/usb/xhci.c）をつなぐ
 *
 *   MODEM=1 でビルドしたときだけ使う（Firmata の代わりに、USB シリアルをモデムに使う）。
 *   受けた文字は tel_rx へ、8 ミリ秒ごとの見回りは tel_tick へ渡す。送る文字は USB シリアルのリングへ積む。
 *   状態が変わるたびに、UART へ "[tel] ..." と書く。
 *   USB シリアルの受信・見回りは usb_task の中で呼ばれる。ここでは待たない。
 *   シェルなどから tel_dial を呼ぶようになったら、usb_task との間で排他が要る（手順④で入れる）。
 */
#include <stdint.h>
#include <stddef.h>
#include "telephony.h"

extern void uart_puts(const char *s);
extern int rv_usbser_on(void);
extern int rv_usbser_write(const uint8_t *p, int n);
extern void (*rv_usbser_rx)(const uint8_t *p, int n);
extern void (*rv_usbser_tick)(void);

static tel_t g_tel;
static int g_link;
static int g_sim = -1, g_reg = -1;

static int tw(void *ctx, const uint8_t *p, int n)
{
    (void)ctx;
    return rv_usbser_write(p, n);
}

static void ev(void *ctx, tel_state_t st, tel_reason_t r, const char *num)
{
    (void)ctx;
    uart_puts("[tel] ");
    uart_puts(tel_state_name(st));
    if (r != TEL_R_NONE) {
        uart_puts(" (");
        uart_puts(tel_reason_name(r));
        uart_puts(")");
    }
    if (num && num[0]) {
        uart_puts(" ");
        uart_puts(num);
    }
    uart_puts("\r\n");
}

static void rx(const uint8_t *p, int n)
{
    tel_rx(&g_tel, p, n);
}

static void tick(void)
{
    if (!rv_usbser_on()) {
        g_link = 0;
        return;
    }
    if (!g_link) {
        g_link = 1;
        uart_puts("[tel] modem link up\r\n");
    }
    tel_tick(&g_tel);
    if (g_sim != tel_sim_ok(&g_tel) || g_reg != tel_reg_ok(&g_tel)) {
        g_sim = tel_sim_ok(&g_tel);
        g_reg = tel_reg_ok(&g_tel);
        uart_puts(g_sim ? "[tel] SIM ready, " : "[tel] SIM not ready, ");
        uart_puts(g_reg ? "registered\r\n" : "not registered\r\n");
    }
}

void telephony_init(void)
{
    tel_init(&g_tel, tw, ev, NULL);
    rv_usbser_rx = rx;
    rv_usbser_tick = tick;
}

tel_t *telephony_get(void)
{
    return &g_tel;
}
