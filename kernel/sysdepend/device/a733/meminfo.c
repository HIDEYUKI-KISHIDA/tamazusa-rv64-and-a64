/* meminfo.c — U-Boot が渡したデバイスツリーの、メモリに関する記述を UART に出す（仕様書 5.11 の最初の確認用）
 *
 *   出すもの: ① 全体の大きさ ② /memory の reg ③ /reserved-memory の子（reg か size、no-map の有無）
 *            ④ 予約の表（デバイスツリーの先頭の mem_rsvmap）⑤ /chosen の linux,initrd-start・end
 *   触るのは RAM（デバイスツリー）だけで、装置のレジスタには触れない。
 *   書式は Devicetree Specification の「Flattened Devicetree」と「/memory」「/reserved-memory」のとおり。
 */
#include <stdint.h>
#include "../../../io/fdt.h"

extern void uart_puts(const char *s);

static void hex(uint64_t v)
{
    static const char h[] = "0123456789abcdef";
    char b[19];
    int i;
    b[0] = '0';
    b[1] = 'x';
    for (i = 0; i < 16; i++) {
        b[2 + i] = h[(v >> ((15 - i) * 4)) & 15];
    }
    b[18] = 0;
    uart_puts(b);
}

static int starts(const char *s, const char *p)
{
    while (*p) {
        if (*s++ != *p++) {
            return 0;
        }
    }
    return 1;
}

static int is(const char *s, const char *p)
{
    while (*p && *s == *p) {
        s++;
        p++;
    }
    return *s == 0 && *p == 0;
}

static uint64_t cells(const uint8_t *p, int n)
{
    uint64_t v = 0;
    int k;
    for (k = 0; k < n; k++) {
        v = (v << 32) | fdt_be32(p + 4 * k);
    }
    return v;
}

static int rsv_off = -1;    /* /reserved-memory の節の位置 */

static int mem_cb(const void *fdt, const struct fdt_node *n, void *arg)
{
    int i, len = 0;
    uint64_t a, s;
    const uint8_t *p;
    (void)arg;

    if (n->depth == 1 && starts(n->name, "memory")) {
        uart_puts("[meminfo] memory node ");
        uart_puts(n->name);
        uart_puts("\r\n");
        for (i = 0; fdt_reg(fdt, n, i, &a, &s); i++) {
            uart_puts("[meminfo]   reg ");
            hex(a);
            uart_puts(" size ");
            hex(s);
            uart_puts("\r\n");
        }
    } else if (n->depth == 1 && is(n->name, "reserved-memory")) {
        rsv_off = n->off;
        uart_puts("[meminfo] reserved-memory\r\n");
    } else if (rsv_off >= 0 && n->parent == rsv_off) {
        uart_puts("[meminfo]   ");
        uart_puts(n->name);
        for (i = 0; fdt_reg(fdt, n, i, &a, &s); i++) {
            uart_puts(" reg ");
            hex(a);
            uart_puts(" size ");
            hex(s);
        }
        p = (const uint8_t *)fdt_getprop(fdt, n->off, "size", &len);
        if (p && len >= 4) {
            uart_puts(" dyn-size ");
            hex(cells(p, len / 4 > 2 ? 2 : len / 4));
        }
        if (fdt_getprop(fdt, n->off, "no-map", &len)) {
            uart_puts(" no-map");
        }
        uart_puts("\r\n");
    } else if (n->depth == 1 && rsv_off >= 0) {
        rsv_off = -1;                                   /* /reserved-memory が終わった */
    }
    return 0;
}

static int chosen_cb(const void *fdt, const struct fdt_node *n, void *arg)
{
    const uint8_t *p;
    int len = 0;
    (void)arg;

    if (n->depth != 1 || !is(n->name, "chosen")) {
        return 0;
    }
    p = (const uint8_t *)fdt_getprop(fdt, n->off, "linux,initrd-start", &len);
    if (p && (len == 4 || len == 8)) {
        uart_puts("[meminfo] initrd-start ");
        hex(cells(p, len / 4));
    }
    p = (const uint8_t *)fdt_getprop(fdt, n->off, "linux,initrd-end", &len);
    if (p && (len == 4 || len == 8)) {
        uart_puts(" end ");
        hex(cells(p, len / 4));
    }
    uart_puts("\r\n");
    return 1;
}

void a733_meminfo_print(uint64_t dtb)
{
    const uint8_t *fdt = (const uint8_t *)(uintptr_t)dtb;
    uint32_t off;
    int guard;

    if (dtb == 0 || (dtb & 7) != 0 || !fdt_valid(fdt)) {
        uart_puts("[meminfo] no valid DTB\r\n");
        return;
    }
    uart_puts("[meminfo] DTB totalsize ");
    hex(fdt_be32(fdt + 4));
    uart_puts("\r\n");

    rsv_off = -1;
    (void)fdt_walk(fdt, mem_cb, 0);

    off = fdt_be32(fdt + 16);                           /* off_mem_rsvmap */
    uart_puts("[meminfo] mem_rsvmap\r\n");
    for (guard = 0; guard < 64; guard++) {
        const uint8_t *e = fdt + off + (uint32_t)guard * 16u;
        uint64_t a = cells(e, 2), s = cells(e + 8, 2);
        if (a == 0 && s == 0) {
            break;
        }
        uart_puts("[meminfo]   ");
        hex(a);
        uart_puts(" size ");
        hex(s);
        uart_puts("\r\n");
    }
    (void)fdt_walk(fdt, chosen_cb, 0);
}
