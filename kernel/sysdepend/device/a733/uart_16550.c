/* uart_16550.c — Allwinner A733 の UART0（16550 互換、DesignWare。レジスタは 4 バイトおき）
 *
 *   通信の速さ（115200bps、8N1）は U-Boot が設定済みなので、そのまま使う。
 *   受信は割込みで入れ物にためる（USB のキーボードの文字も同じ入れ物に入れる）。
 */
#include <stdint.h>
#include <board_hw.h>
#include <rv_priv.h>
#include "fbcon.h"

#define REG(off)   (*(volatile uint32_t *)(RV_IO(BOARD_UART_BASE) + (off)))
#define UART_THR   REG(0x00)    /* 送信（書き込み） */
#define UART_RBR   REG(0x00)    /* 受信（読み出し） */
#define UART_IER   REG(0x04)
#define UART_LSR   REG(0x14)
#define LSR_DR     (1u << 0)    /* 受信データあり */
#define LSR_THRE   (1u << 5)    /* 送信の入れ物が空 */
#define LSR_ERR    ((1u << 2) | (1u << 3) | (1u << 4))     /* パリティ・フレーミングの誤り、ブレーク */

extern int tk_dly_tsk(long tmo);

#define UART_IIR    REG(0x08)
#define UART_USR    REG(0x7C)    /* DesignWare: これを読むと busy の割込みが消える */
#define IER_RX      (1u << 0)
#define IIR_BUSY    0x7u
#define IIR_RX_TIMEOUT  0x0Cu
#define LSR_BI          0x10u
#define RX_SIZE     256

void uart_pl011_init(void)      /* 名前は QEMU 版（PL011）と同じにしてある */
{
    UART_IER = 0;               /* 受信割込みは rv_uart_irq_init で */
}

/* カーネルの記録（dmesg 用。linux_procfs.c）。ないときは何もしない */
extern void rv_klog_putc(char c) __attribute__((weak));

void uart_putc(char c)
{
    if (rv_klog_putc) {
        rv_klog_putc(c);
    }
    while (!(UART_LSR & LSR_THRE)) { }
    UART_THR = (uint32_t)(unsigned char)c;
    a733_fbcon_putc(c);         /* 同じ内容を画面にも出す */
}

void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

/* ---- 受信 ----
 * 入れ物の扱いは QEMU 版（uart_pl011.c）と同じ。USB のキーボードの文字も rv_uart_inject で同じ入れ物に入る */
extern int  tk_wup_tsk(int tskid);
extern int  tk_slp_tsk(int tmout);
extern int  tk_get_tid(void);
extern void gic_spi_enable(unsigned irq);
#define TMO_FEVR   (-1)

static volatile uint8_t  rx_buf[RX_SIZE];
static volatile unsigned rx_head, rx_tail;  /* head = 次に書く、tail = 次に読む */
static volatile int      rx_waiter;         /* 入力を待っているタスク（0 = なし） */
volatile unsigned long   rv_uart_irq_count;
volatile unsigned long   rv_uart_rx_dropped;

__attribute__((weak)) int rv_tty_rx_hook(int c) { (void)c; return 0; }

void rv_uart_irq_init(void)
{
    (void)UART_USR;
    UART_IER = IER_RX;
    gic_spi_enable(BOARD_UART_IRQ);
}

void rv_uart_inject(int c)
{
    unsigned long st = RV_IRQ_SAVE();
    int wake = 0;

    if (!rv_tty_rx_hook(c)) {
        unsigned next = (rx_head + 1) % RX_SIZE;
        if (next == rx_tail) {
            rv_uart_rx_dropped++;
        } else {
            rx_buf[rx_head] = (uint8_t)c;
            rx_head = next;
            wake = rx_waiter;
            rx_waiter = 0;
        }
    }
    RV_IRQ_RESTORE(st);
    if (wake > 0) {
        tk_wup_tsk(wake);
    }
}

int rv_uart_irq(unsigned irq)
{
    if (irq != BOARD_UART_IRQ) {
        return 0;
    }
    rv_uart_irq_count++;
    {
        uint32_t iir = UART_IIR;

        /* DesignWare の UART は、データがないのに「受信タイムアウト」の割込みを出し続けることがある。
         * 空読みすると止まる（Linux の drivers/tty/serial/8250/8250_dw.c の dw8250_handle_irq にならう） */
        if ((iir & 0x3Fu) == IIR_RX_TIMEOUT && !(UART_LSR & (LSR_DR | LSR_BI))) {
            (void)UART_RBR;
        }
        if ((iir & 0xFu) == IIR_BUSY) {
            (void)UART_USR;
        }
    }
    for (int n = 0; n < RX_SIZE; n++) {
        uint32_t lsr = UART_LSR;
        int c;
        if (!(lsr & LSR_DR)) {
            break;
        }
        c = (int)(UART_RBR & 0xFFu);
        if (!(lsr & LSR_ERR)) {         /* 何もつないでいない受信線の雑音は捨てる */
            rv_uart_inject(c);
        }
    }
    return 1;
}

int rv_uart_try_getc(void)
{
    unsigned long st = RV_IRQ_SAVE();
    int c = -1;

    if (rx_tail != rx_head) {
        c = rx_buf[rx_tail];
        rx_tail = (rx_tail + 1) % RX_SIZE;
    }
    RV_IRQ_RESTORE(st);
    return c;
}

int rv_uart_rx_available(void)
{
    return rx_tail != rx_head;
}

/* 1 文字取り出す。なければ届くまで眠るが、intr() が 1 を返したら -1（シグナルで中断） */
int rv_uart_getc_wait_intr(int (*intr)(void))
{
    for (;;) {
        unsigned long st;
        int c = -1;

        if (intr != 0 && intr()) {
            return -1;
        }
        st = RV_IRQ_SAVE();
        if (rx_tail != rx_head) {
            c = rx_buf[rx_tail];
            rx_tail = (rx_tail + 1) % RX_SIZE;
        } else {
            rx_waiter = tk_get_tid();
        }
        RV_IRQ_RESTORE(st);
        if (c >= 0) {
            return c;
        }
        tk_slp_tsk(TMO_FEVR);           /* 割込みが先に来ていても、起床要求が数えられているのですぐ戻る */
    }
}

int rv_uart_getc_wait(void)
{
    return rv_uart_getc_wait_intr(0);
}


void rv_uart_loopback(int on) { (void)on; }
