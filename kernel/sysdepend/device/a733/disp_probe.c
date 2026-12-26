/* disp_probe.c — U-Boot が点けた画面の手がかりを UART に出す（A733 の最初の確認用）
 *
 *   ① デバイスツリー（U-Boot から x0 で渡る）を読み、画面に関係しそうなノードの値を出す。
 *      Orange Pi の DTS では sunxi-drm ノードに fb_base（0 のまま。U-Boot が書き換える作りと思われる）がある。
 *      ほかに simple-framebuffer、chosen、名前に disp / fb / logo / drm を含む項目も出す。
 *      → 触るのは RAM だけで、安全。
 *   ② 画面の部品（DE・TCON0・DSI・HDMI）のレジスタを数語ずつ出す。
 *      → -DA733_DISP_PROBE_REGS をつけたときだけ。
 *      クロックが止まっている部品を読むと、バスが止まる（応答がなくなる）ことがある。
 *      実機で、先に①だけで試してから、②を試すこと。
 *   出典: Orange Pi の Linux（orange-pi-5.15-sun60iw2）の sun60iw2p1.dtsi の各ノードの先頭アドレス
 *         DE 0x0500_0000、TCON0 0x0550_1000、DSI0 0x0550_6000、DSI1 0x0550_8000、HDMI0 0x0552_0000
 *         TCON の各レジスタの意味は A733 ユーザーマニュアル 15.1（TCON_LCD）。
 *   デバイスツリーの書式（FDT）は Devicetree Specification の「Flattened Devicetree」のとおり。
 */
#include <stdint.h>
#include <rv_priv.h>

extern void uart_puts(const char *s);
extern uint64_t rv_boot_dtb;

#define FDT_MAGIC       0xd00dfeedu
#define FDT_BEGIN_NODE  1u
#define FDT_END_NODE    2u
#define FDT_PROP        3u
#define FDT_NOP         4u
#define FDT_END         9u

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void hex(uint64_t v, int digits)
{
    static const char h[] = "0123456789abcdef";
    char b[17];
    int i;
    for (i = 0; i < digits; i++) {
        b[i] = h[(v >> ((digits - 1 - i) * 4)) & 15];
    }
    b[digits] = 0;
    uart_puts(b);
}

static int has(const char *s, const char *key)      /* s の中に key があるか */
{
    for (; *s; s++) {
        const char *a = s, *b = key;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (!*b) {
            return 1;
        }
    }
    return 0;
}

static int interesting(const char *name)
{
    return has(name, "drm") || has(name, "disp") || has(name, "fb") || has(name, "logo") ||
           has(name, "framebuffer") || has(name, "chosen") || has(name, "bootargs") ||
           has(name, "boot_disp") || has(name, "width") || has(name, "height") || has(name, "stride");
}

/* 値を出す: 4 の倍数の長さなら 32 ビットの並び（最大 8 個）、文字列らしければ文字列 */
static void show_value(const uint8_t *v, uint32_t len)
{
    uint32_t i;
    int text = (len > 1 && v[len - 1] == 0);
    for (i = 0; text && i + 1 < len; i++) {
        if (v[i] < 0x20 || v[i] > 0x7e) {
            text = 0;
        }
    }
    if (text) {
        uart_puts("\"");
        uart_puts((const char *)v);
        uart_puts("\"");
    } else if ((len & 3u) == 0 && len <= 32) {
        for (i = 0; i < len; i += 4) {
            uart_puts("0x");
            hex(be32(v + i), 8);
            uart_puts(" ");
        }
    } else {
        uart_puts("(");
        hex(len, 1);
        uart_puts(" bytes)");
    }
}

static void fdt_probe(void)
{
    const uint8_t *base = (const uint8_t *)(uintptr_t)rv_boot_dtb;
    const uint8_t *st, *strs;
    uint32_t off_st, off_str, total, off = 0;
    int depth = 0, shown_depth = -1;
    char path[8][48];

    if (rv_boot_dtb == 0 || be32(base) != FDT_MAGIC) {
        uart_puts("[disp] DTB なし（x0 が 0、または見出しが違う）\r\n");
        return;
    }
    total = be32(base + 4);
    off_st = be32(base + 8);
    off_str = be32(base + 12);
    st = base + off_st;
    strs = base + off_str;
    uart_puts("[disp] DTB at 0x");
    hex(rv_boot_dtb, 16);
    uart_puts(" size 0x");
    hex(total, 8);
    uart_puts("\r\n");

    for (;;) {
        uint32_t tag = be32(st + off);
        off += 4;
        if (tag == FDT_BEGIN_NODE) {
            const char *name = (const char *)(st + off);
            uint32_t n = 0;
            while (name[n]) {
                n++;
            }
            off += (n + 1 + 3) & ~3u;
            if (depth < 8) {
                uint32_t k;
                for (k = 0; k < 47 && name[k]; k++) {
                    path[depth][k] = name[k];
                }
                path[depth][k] = 0;
            }
            depth++;
        } else if (tag == FDT_END_NODE) {
            depth--;
            if (shown_depth >= depth) {
                shown_depth = -1;
            }
        } else if (tag == FDT_PROP) {
            uint32_t len = be32(st + off);
            uint32_t nameoff = be32(st + off + 4);
            const char *pname = (const char *)(strs + nameoff);
            const uint8_t *val = st + off + 8;
            const char *node = (depth >= 1 && depth <= 8) ? path[depth - 1] : "";
            int node_hit = interesting(node);
            int prop_hit = interesting(pname);
            /* 値が compatible の文字列に simple-framebuffer を含む場合も拾う */
            if (!node_hit && !prop_hit && pname[0] == 'c' && has(pname, "compatible") && has((const char *)val, "framebuffer")) {
                prop_hit = 1;
            }
            if (node_hit || prop_hit) {
                uart_puts("[disp] ");
                uart_puts(node);
                uart_puts(" / ");
                uart_puts(pname);
                uart_puts(" = ");
                show_value(val, len);
                uart_puts("\r\n");
            }
            off += 8 + ((len + 3) & ~3u);
        } else if (tag == FDT_NOP) {
            /* 何もしない */
        } else {
            break;      /* FDT_END、または壊れている */
        }
        if (off >= be32(base + 36)) {   /* size_dt_struct */
            break;
        }
    }
    (void)shown_depth;
}

#ifdef A733_DISP_PROBE_REGS
static void dump(const char *label, uint64_t pa, uint32_t first, uint32_t count)
{
    uint32_t i;
    uart_puts("[disp] ");
    uart_puts(label);
    uart_puts("\r\n");
    for (i = 0; i < count; i++) {
        uint32_t off = first + i * 4;
        uart_puts("  +0x");
        hex(off, 4);
        uart_puts(" = 0x");
        hex(*(volatile uint32_t *)(RV_IO(pa) + off), 8);
        uart_puts("\r\n");
    }
}

static void regs_probe(void)
{
    /* TCON0 の先頭（マニュアル 15.1: TCON_GCTL_REG は +0x0000、TCON0_CTL_REG は +0x0040 など）。
     * 意味の確認は実機の値を見てから */
    dump("TCON0 0x05501000 (+0x00〜+0x0c)", 0x05501000UL, 0x00, 4);
    dump("TCON0 0x05501000 (+0x40〜+0x5c: 制御と画面タイミング)", 0x05501000UL, 0x40, 8);
    dump("DE 0x05000000 (+0x00〜+0x0c)", 0x05000000UL, 0x00, 4);
}
#endif

void a733_disp_probe(void)
{
    fdt_probe();
#ifdef A733_DISP_PROBE_REGS
    regs_probe();
#else
    uart_puts("[disp] レジスタの読み出しは省略（-DA733_DISP_PROBE_REGS で有効）\r\n");
#endif
}
