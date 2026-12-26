/* kernel/tk/m52_qttodo_test.c — M52: Qt の ToDo が Tamazusa 上で動く
 *
 *   ディスクの todo.elf を、やること(seed-todo.ics: 「買い物」、期限 2026-12-20、優先度 高)を取り込んで動かす。保存先は /tmp(1 件 1 ファイル todo-<番号>.ics)。
 *   1. 取り込み: 一覧に「[ ] 高 2026-12-20 買い物」が 1 件、未完 1
 *   2. 「追加」を押して題名「ab」を入れ、「保存」→ 2 件、期限のある「買い物」が先で、「ab」は 2 番目
 *   3. 保存した直後に選ばれている「ab」を「完了」→ 「[x]」になって下へ移る(未完 1)
 *   4. 先頭(買い物)を「編集」で「c」を足して「保存」→ 2 件のまま、優先度と期限は変わらない
 *   5. 「完了を隠す」→ 1 件だけ見える(完了した買い物が消える)
 *   6. 「削除」を 2 回(2 段階)押す → 1 件になる
 *   7. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M52] PASS
 */
#include <stdint.h>
#include <stddef.h>
#include <tk/tkernel.h>
#include "../fs/tarfs.h"

extern void uart_puts(const char *s);
struct rv_uproc;
extern struct rv_uproc *rv_linux_load_path(const char *path, const char *const argv[],
                                           const char *const envp[], long *err);
extern long rv_linux_run_process(struct rv_uproc *p);
extern int rv_linux_proc_count(void);
extern int rv_page_free_count(void);
extern int rv_usock_count(void);
extern void rv_console_set_test_input(const char *s);
extern void rv_console_capture(int on);
extern const char *rv_console_captured(void);
extern int rv_fb_map_count(void);
extern int rv_tmp_unlink(const char *name);
extern int rv_usb_kbd_on(void);
extern int rv_usb_ptr_on(void);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M52] OK   " : "[M52] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static const char *find(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return h;
        }
    }
    return NULL;
}

static volatile int inj_done, inj_stop;

/* "QT btn <label> <x> <y>" の行から、label のボタンの位置（Qt の画面の座標）を読む */
static int btn_pos(const char *label, int *x, int *y)
{
    char key[48] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 40) {
        key[i++] = *label++;
    }
    key[i++] = ' ';
    key[i] = 0;
    p = find(rv_console_captured(), key);
    if (p == NULL) {
        return -1;
    }
    p += i;
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *x = v;
    if (*p == ' ') {
        p++;
    }
    v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    *y = v;
    return 0;
}

static void click(const char *label)
{
    int x, y;
    if (btn_pos(label, &x, &y) != 0) {
        return;
    }
    x = x * 1023 / 639;                 /* 装置の座標（最大 1023×767）。Qt は画面 640×400 へ拡縮する */
    y = y * 767 / 399;
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 1, 0);
    tk_dly_tsk(80);
    rv_evdev_ptr(x, y, 0, 0);
    tk_dly_tsk(150);
}

static int count_of(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;
    while ((p = find(p, needle)) != NULL) {
        n++;
        p++;
    }
    return n;
}

static void type_key(uint8_t code)
{
    uint8_t none[8] = { 0 }, k[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    k[2] = code;
    rv_evdev_kbd(k, none);
    tk_dly_tsk(60);
    rv_evdev_kbd(none, k);
    tk_dly_tsk(100);
}


static void wait_count(const char *needle, int n, int ticks)
{
    int i;
    for (i = 0; i < ticks && count_of(rv_console_captured(), needle) < n; i++) {
        tk_dly_tsk(10);
    }
}

static void injector(INT stacd, void *exinf)
{
    int i;
    (void)stacd;
    (void)exinf;
    for (i = 0; i < 6000 && !inj_stop; i++) {           /* 最大 60 秒 */
        if (find(rv_console_captured(), "QT todo ready") != NULL) {
            tk_dly_tsk(200);
            click("\xE8\xBF\xBD\xE5\x8A\xA0");          /* 追加 */
            wait_count("QT todo ready", 2, 300);
            tk_dly_tsk(200);
            type_key(0x04);                              /* a */
            type_key(0x05);                              /* b */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("\xE5\xAE\x8C\xE4\xBA\x86");          /* 完了(保存した直後は、今保存した ab が選ばれている) */
            tk_dly_tsk(500);
            click("\xE7\xB7\xA8\xE9\x9B\x86");          /* 編集(完了のあとは先頭の買い物が選ばれる) */
            wait_count("QT todo ready", 3, 300);
            tk_dly_tsk(200);
            type_key(0x06);                              /* c */
            click("\xE4\xBF\x9D\xE5\xAD\x98");          /* 保存 */
            tk_dly_tsk(500);
            click("\xE5\xAE\x8C\xE4\xBA\x86\xE3\x82\x92\xE9\x9A\xA0\xE3\x81\x99");   /* 完了を隠す */
            tk_dly_tsk(500);
            click("\xE5\x89\x8A\xE9\x99\xA4");          /* 削除(1 回目: 確認に変わる) */
            tk_dly_tsk(300);
            click("\xE5\x89\x8A\xE9\x99\xA4");          /* 削除(2 回目) */
            tk_dly_tsk(500);
            inj_done = 1;
            break;
        }
        tk_dly_tsk(10);
    }
    tk_ext_tsk();
}

int m52_run_qttodo_test(void)
{
    static const char *const argv[] = { "todo.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs",
                                        "TODO_DIR=/tmp", "TODO_TODAY=2026-12-11", "TODO_IMPORT=/seed-todo.ics", "QT_APP_TIMEOUT_MS=25000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1, k;
    long r;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M52] Qt todo test\r\n");
    if (tarfs_find("todo.elf", &f) != 1) {
        uart_puts("[M52] SKIP (no todo.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M52] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("todo.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M52] load failed\r\n[M52] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k2;
        for (k2 = 0; k2 < sizeof(ct); k2++) {
            q[k2] = 0;
        }
    }
    ct.tskatr = TA_HLNG | TA_RNG0;
    ct.itskpri = 8;
    ct.stksz = 2048;
    ct.task = (FP)injector;
    rv_console_set_test_input("");
    rv_console_capture(1);
    tid = tk_cre_tsk(&ct);
    if (tid > 0) {
        tk_sta_tsk(tid, 0);
    }
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "buttons and keys were used after the program said it was ready");
    pass &= check(find(out, "QT todo import ok=1") != NULL, "an .ics todo is imported");
    pass &= check(find(out, "QT todo shown=1 open=1 total=1") != NULL
                  && find(out, "QT todo list 0 [ ] \xE9\xAB\x98 2026-12-20 \xE8\xB2\xB7\xE3\x81\x84\xE7\x89\xA9\n") != NULL, "the list shows [ ] high 2026-12-20 kaimono");
    pass &= check(find(out, "QT todo saved n=2 ok=1") != NULL && find(out, "QT todo shown=2 open=2 total=2") != NULL
                  && find(out, "QT todo list 1 [ ] \xE6\x99\xAE ab\n") != NULL, "a new todo typed on the keyboard is saved (2 todos, the one with a due date first)");
    pass &= check(find(out, "QT todo done id=2 state=1 ok=1") != NULL && find(out, "QT todo shown=2 open=1 total=2") != NULL
                  && find(out, "QT todo list 1 [x] \xE6\x99\xAE ab\n") != NULL, "done: ab is marked [x] and moved to the bottom");
    pass &= check(count_of(out, "QT todo saved n=2 ok=1") >= 2 && (find(out, "QT todo list 0 [ ] \xE9\xAB\x98 2026-12-20 \xE8\xB2\xB7\xE3\x81\x84\xE7\x89\xA9" "c\n") != NULL
                  || find(out, "QT todo list 0 [ ] \xE9\xAB\x98 2026-12-20 c\xE8\xB2\xB7\xE3\x81\x84\xE7\x89\xA9\n") != NULL),
                  "editing rewrites the todo: still 2, title changed, priority and due date kept");
    pass &= check(find(out, "QT todo shown=1 open=1 total=2") != NULL, "hide done: only 1 of 2 is shown");
    pass &= check(find(out, "QT todo deleted n=1") != NULL, "delete (pressed twice) removes one todo");
    for (k = 1; k <= 8; k++) {                          /* 保存先(/tmp はメモリ)を片付けてから、ページを数える */
        char nm[16] = "todo-0.ics";
        nm[5] = (char)('0' + k);
        rv_tmp_unlink(nm);
    }
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M52] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M52] PASS\r\n" : "[M52] FAIL\r\n");
    return pass;
}
