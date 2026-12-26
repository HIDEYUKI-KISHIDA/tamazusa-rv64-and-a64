/* kernel/tk/m66_qtdialer_tel_test.c — M66: Qt のダイヤラー（apps/dialer）が、通話の下回り（/dev/tel → AT コマンド → 疑似モデム）で発信する（MODEM=1）
 *
 *   ディスクの dialer.elf を動かす。プログラムが "QT dialer ready" の前に、各ボタンの中央の位置を "QT btn <字> <x> <y>" で書くので、
 *   その位置へ evdev からボタンの押下・解放を入れる（発信・消すは、字の代わりに CALL・DEL と書く）。
 *   MODEM=1 のとき、USB シリアルに tools/modem_sim.py（疑似モデム。相手は出る）がつながっている。
 *   1. 「1 1 9」と押して発信を押すと、/dev/tel へ dial が届き、モデムの答えで 発信中 → 呼出し中 → 通話中 と進む
 *   2. 呼出し中のあいだ呼出音が音の装置へ流れ、通話中になると止まる
 *   3. もう一度押すと切れて、理由が「自分で切った」になる
 *   4. 0 で終わり、mmap の数・プロセス表・ページ・ソケットが元に戻る
 *
 * 合格の目印: [M66] PASS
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
extern int rv_usb_kbd_on(void);
extern int virtio_snd_present(void);
extern volatile unsigned long rv_snd_bytes;
extern int rv_usb_ptr_on(void);
extern void rv_evdev_kbd(const uint8_t *r, const uint8_t *prev);
extern void rv_evdev_ptr(int x, int y, int buttons, int wheel);

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M66] OK   " : "[M66] NG   ");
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
    char key[16] = "QT btn ";
    const char *p;
    int i = 7, v;
    while (*label && i < 12) {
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

static int wait_for(const char *s, int ms)
{
    int i;
    for (i = 0; i < ms / 10 && !inj_stop; i++) {
        if (find(rv_console_captured(), s) != NULL) {
            return 1;
        }
        tk_dly_tsk(10);
    }
    return 0;
}

static void injector(INT stacd, void *exinf)
{
    (void)stacd;
    (void)exinf;
    if (wait_for("QT dialer ready", 20000)) {
        tk_dly_tsk(3000);                               /* モデムの起動の問い合わせ（SIM・在圏）が済むのを待つ */
        click("1");
        click("1");
        click("9");
        click("CALL");
        if (wait_for("QT tel state=active", 15000)) {
            tk_dly_tsk(500);
            click("CALL");                              /* 切る */
            wait_for("QT tel state=ended", 5000);
            inj_done = 1;
        }
    }
    tk_ext_tsk();
}

int m66_run_qtdialer_tel_test(void)
{
    static const char *const argv[] = { "dialer.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", "QT_QPA_PLATFORM=linuxfb", "QT_QPA_FONTDIR=/",
                                        "QT_QPA_EVDEV_KEYBOARD_PARAMETERS=/dev/input/event0",
                                        "QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event1:abs", "QT_APP_TIMEOUT_MS=40000", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count(), us0 = rv_usock_count();
    int pass = 1;
    long r;
    unsigned long snd0 = rv_snd_bytes;
    T_CTSK ct;
    ID tid;

    uart_puts("\r\n[M66] Qt dialer test\r\n");
    if (tarfs_find("dialer.elf", &f) != 1) {
        uart_puts("[M66] SKIP (no dialer.elf)\r\n");
        return 1;
    }
    if (!rv_usb_kbd_on() || !rv_usb_ptr_on()) {
        uart_puts("[M66] SKIP (no USB keyboard and tablet)\r\n");
        return 1;
    }
    p = rv_linux_load_path("dialer.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M66] load failed\r\n[M66] FAIL\r\n");
        return 0;
    }
    inj_done = inj_stop = 0;
    {
        unsigned char *q = (unsigned char *)&ct;
        unsigned k;
        for (k = 0; k < sizeof(ct); k++) {
            q[k] = 0;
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
    /* 電卓は終わらない（15 秒で自分で終わる）ので、操作が済んだら試験が止める代わりに、時間切れで終わるのを待つ */
    r = rv_linux_run_process(p);
    inj_stop = 1;
    tk_dly_tsk(30);
    if (tid > 0) {
        tk_del_tsk(tid);
    }
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    pass &= check(inj_done, "buttons were pressed, the call went through to the end");
    pass &= check(find(out, "QT num=119\n") != NULL, "1 1 9 shows 119");
    pass &= check(find(out, "QT dial 119 kind=emergency\n") != NULL, "dialing 119 was accepted by /dev/tel as an emergency call");
    pass &= check(find(out, "QT tel state=alerting") != NULL, "the modem moved the call to alerting");
    pass &= check(find(out, "QT tel state=alerting") != NULL && find(find(out, "QT tel state=alerting"), "QT tel state=active") != NULL,
                  "the remote side answered: alerting then active");
    pass &= check(find(out, "QT tel state=ended reason=local") != NULL, "hanging up ended the call with reason local");
    if (virtio_snd_present())
        pass &= check(rv_snd_bytes - snd0 > 20000, "the ringback tone was written to /dev/dsp while alerting (virtio-sound)");
    pass &= check(r == 0 && rv_fb_map_count() == 0 && rv_linux_proc_count() == 0 && rv_usock_count() == us0
                  && rv_page_free_count() == free0,
                  "exit 0; map count 0, process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M66] output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M66] PASS\r\n" : "[M66] FAIL\r\n");
    return pass;
}
