/* fbcon.c — U-Boot が表示に使っている画面メモリに、起動の記録を文字で出す（Orange Pi 4 Pro）
 *
 *   画面の場所の受け取り方は、U-Boot（orangepi の v2018.05-sun60iw2）の
 *   drivers/video/drm/sunxi_drm_drv.c の sunxi_drm_kernel_para_flush() にならう:
 *     デバイスツリーの /soc…/sunxi-drm/booting-0 の logo = <番地 幅 高さ depth>
 *     画面は ARGB8888、1 行は 幅 × 4 バイト
 *   起動スクリプトで fdt_high=0xffffffff にして、書き込まれたデバイスツリーがそのまま渡るようにする。
 *   下の行まで来たら、全体を 1 行ずつ上へ流す。やり方は Linux の drivers/video/fbdev/core/fbcon.c の
 *   SCROLL_REDRAW（fbcon_redraw）にならう: 画面メモリは読むのが遅いので読まず、表示中の文字の控えを持ち、
 *   変わる文字だけを描き直す。1 度に流す行数 1 は U-Boot の CONFIG_CONSOLE_SCROLL_LINES の既定値と同じ。
 *   1 文字の中でも変わる点だけを書くのと、表示の間は割込みを止めるのは独自のもの。
 *   端末の制御は VT100 のうちシェルの行の編集で使うもの（ESC [ の A B C D H f J K）だけで、
 *   ほか（色など）は読み飛ばす。カーソルは文字の下の部分の白黒を反転して示す。
 */
#include <stdint.h>
#include <rv_priv.h>
#include "../../../io/fdt.h"
#include "../../../gui/font16.h"
#include "fbcon.h"

#define FG      0xFFFFFFFFu
#define BG      0xFF000000u
#define MARGIN  16
#define ROWS_MAX 72                      /* 受け付ける画面の大きさ（下の a733_fbcon_init）で足りる数 */
#define COLS_MAX 512

struct fb_info {
    uint32_t base, width, height;
};

static uint32_t fb_base, fb_w, fb_h;     /* fb_base が 0 なら画面なし */
static unsigned scale, cols, rows, col, row, esc;
static unsigned par[2], npar;            /* ESC [ の数の引数 */
static uint8_t text[ROWS_MAX][COLS_MAX]; /* 表示中の文字の控え（画面の点と常に一致させる） */

static int name_is_booting(const char *s)
{
    const char *p = "booting-";
    while (*p) {
        if (*s++ != *p++) {
            return 0;
        }
    }
    return 1;
}

static int find_cb(const void *fdt, const struct fdt_node *n, void *arg)
{
    struct fb_info *f = (struct fb_info *)arg;
    const uint8_t *v;
    int len = 0;

    if (!name_is_booting(n->name)) {
        return 0;
    }
    v = (const uint8_t *)fdt_getprop(fdt, n->off, "logo", &len);
    if (v == 0 || len < 12) {
        return 0;
    }
    f->base = fdt_be32(v);
    f->width = fdt_be32(v + 4);
    f->height = fdt_be32(v + 8);
    return 1;
}

static volatile uint32_t *line_ptr(uint32_t y)
{
    return (volatile uint32_t *)RV_IO(fb_base) + (uintptr_t)y * fb_w;
}

/* (x, y) から幅 w・高さ n を地の色にする。画面は装置と同じ形で写しているので、なるべく 8 バイトずつ書く */
static void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t n)
{
    const uint64_t bg2 = ((uint64_t)BG << 32) | BG;
    uint32_t i, j;

    for (j = 0; j < n && y + j < fb_h; j++) {
        volatile uint32_t *p = line_ptr(y + j) + x;
        for (i = 0; i < w && ((uintptr_t)(p + i) & 7) != 0; i++) {
            p[i] = BG;
        }
        for (; i + 2 <= w; i += 2) {
            *(volatile uint64_t *)(p + i) = bg2;
        }
        if (i < w) {
            p[i] = BG;
        }
    }
}

/* r 行 c 桁の文字を ch にする。今の文字（控え）と違う点だけを書く */
static void set_cell(unsigned r, unsigned c, unsigned ch)
{
    const uint8_t *was, *now;
    uint32_t x0, y0;
    unsigned x, y, i, j;

    if (text[r][c] == ch) {
        return;
    }
    was = font16_narrow_bits[text[r][c] - 0x20];        /* 表の先頭は ASCII の 0x20〜0x7e */
    now = font16_narrow_bits[ch - 0x20];
    x0 = MARGIN + c * 8 * scale;
    y0 = MARGIN + r * 16 * scale;
    for (y = 0; y < 16; y++) {
        unsigned diff = was[y] ^ now[y];
        for (x = 0; diff != 0 && x < 8; x++) {
            uint32_t color = (now[y] & (0x80u >> x)) ? FG : BG;
            if (!(diff & (0x80u >> x))) {
                continue;
            }
            for (j = 0; j < scale; j++) {
                volatile uint32_t *p = line_ptr(y0 + y * scale + j) + x0 + x * scale;
                if (scale == 2 && ((uintptr_t)p & 7) == 0) {
                    *(volatile uint64_t *)p = ((uint64_t)color << 32) | color;
                } else {
                    for (i = 0; i < scale; i++) {
                        p[i] = color;
                    }
                }
            }
        }
    }
    text[r][c] = (uint8_t)ch;
}

/* r 行の from 桁から終わりまでを消す */
static void clear_cells(unsigned r, unsigned from)
{
    unsigned c;
    for (c = from; c < cols; c++) {
        set_cell(r, c, ' ');
    }
}

static void clear_row(unsigned r)
{
    clear_cells(r, 0);
}

/* 全体を 1 行上へ流し、いちばん下の行を空ける */
static void scroll_up(void)
{
    unsigned r, c;
    for (r = 0; r + 1 < rows; r++) {
        for (c = 0; c < cols; c++) {
            set_cell(r, c, text[r + 1][c]);
        }
    }
    clear_row(rows - 1);
}

/* 今の位置のカーソルを出す／消す（同じ操作を 2 回で元に戻る） */
static void flip_cursor(void)
{
    uint32_t x0 = MARGIN + (col < cols ? col : cols - 1) * 8 * scale;
    uint32_t y0 = MARGIN + row * 16 * scale;
    unsigned x, y;

    for (y = 14 * scale; y < 16 * scale; y++) {
        volatile uint32_t *p = line_ptr(y0 + y) + x0;
        for (x = 0; x < 8 * scale; x++) {
            p[x] ^= 0x00FFFFFFu;
        }
    }
}

static void new_line(void)
{
    col = 0;
    if (row + 1 < rows) {
        row++;
    } else {
        scroll_up();
    }
}

int a733_fbcon_init(uint64_t dtb)
{
    const void *fdt = (const void *)(uintptr_t)dtb;
    struct fb_info f = { 0, 0, 0 };
    unsigned r, c;

    if (dtb == 0 || (dtb & 7) != 0 || !fdt_valid(fdt)) {
        return 0;
    }
    if (fdt_walk(fdt, find_cb, &f) != 1) {
        return 0;
    }
    if (f.base < 0x40000000u || (f.base & 3) != 0 || f.width < 320 || f.width > 4096 ||
        f.height < 200 || f.height > 2304 ||
        (uint64_t)f.base + (uint64_t)f.width * f.height * 4u > 0x100000000ULL) {
        return 0;
    }
    fb_base = f.base;
    fb_w = f.width;
    fb_h = f.height;
    scale = fb_h >= 600 ? 2 : 1;
    cols = (fb_w - 2 * MARGIN) / (8 * scale);
    rows = (fb_h - 2 * MARGIN) / (16 * scale);
    if (cols > COLS_MAX) {
        cols = COLS_MAX;
    }
    if (rows > ROWS_MAX) {
        rows = ROWS_MAX;
    }
    col = row = esc = 0;
    fill_rect(0, 0, fb_w, fb_h);        /* ロゴを消す */
    for (r = 0; r < ROWS_MAX; r++) {
        for (c = 0; c < COLS_MAX; c++) {
            text[r][c] = ' ';
        }
    }
    flip_cursor();
    asm volatile("dsb sy" ::: "memory");
    return 1;
}

/* 今の位置から行の終わりまでを消す */
static void erase_to_eol(void)
{
    clear_cells(row, col);
}

/* ESC [ 引数 final を実行する */
static void control(unsigned final)
{
    unsigned n = par[0] ? par[0] : 1;
    unsigned r;

    switch (final) {
    case 'A':
        row = row >= n ? row - n : 0;
        break;
    case 'B':
        row = row + n < rows ? row + n : rows - 1;
        break;
    case 'C':
        col = col + n < cols ? col + n : cols - 1;
        break;
    case 'D':
        col = col >= n ? col - n : 0;
        break;
    case 'H':
    case 'f':
        row = par[0] ? (par[0] <= rows ? par[0] - 1 : rows - 1) : 0;
        col = par[1] ? (par[1] <= cols ? par[1] - 1 : cols - 1) : 0;
        break;
    case 'K':
        if (par[0] == 0) {
            erase_to_eol();
        } else if (par[0] == 2) {
            clear_row(row);
        }
        break;
    case 'J':
        if (par[0] == 0) {
            erase_to_eol();
            for (r = row + 1; r < rows; r++) {
                clear_row(r);
            }
        } else if (par[0] >= 2) {
            for (r = 0; r < rows; r++) {
                clear_row(r);
            }
        }
        break;
    default:
        break;
    }
}

static void put(unsigned c)
{
    if (esc) {                          /* 端末の制御の並び（ESC [ 数;数 英字） */
        if (esc == 1) {
            esc = (c == '[') ? 2 : 0;
            par[0] = par[1] = npar = 0;
        } else if (c >= '0' && c <= '9') {
            if (npar < 2 && par[npar] < 1000) {
                par[npar] = par[npar] * 10 + (c - '0');
            }
        } else if (c == ';') {
            npar++;
        } else if (c >= 0x40 && c <= 0x7e) {
            esc = 0;
            control(c);
        }
        return;
    }
    if (c == 0x1b) {
        esc = 1;
    } else if (c == '\n') {
        new_line();
    } else if (c == '\r') {
        col = 0;
    } else if (c == '\b') {
        if (col > 0) {
            col--;
        }
    } else if (c == '\t') {
        do {
            put(' ');
        } while (col % 8 != 0);
    } else if (c >= 0x20 && c != 0x7f && !(c >= 0x80 && c < 0xc0)) {
        if (col >= cols) {
            new_line();
        }
        set_cell(row, col, c < 0x7f ? c : '?');     /* ASCII 以外は 1 文字を ? にする */
        col++;
    }
}

void a733_fbcon_putc(char ch)
{
    unsigned long st;

    if (fb_base == 0) {
        return;
    }
    st = RV_IRQ_SAVE();                 /* 途中で別の表示が入ると、控えと画面が食い違う */
    flip_cursor();
    put((unsigned char)ch);
    flip_cursor();
    RV_IRQ_RESTORE(st);
}
