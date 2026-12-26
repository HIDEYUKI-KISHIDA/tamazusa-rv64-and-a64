/* kernel/tk/m42_thread_test.c — M42: スレッド（CLONE_THREAD・futex・スレッドの終了）
 *
 *   ディスクの thrtest.elf（musl の pthread を使うプログラム）を動かし、
 *   1. 13 項目（生成と join、mutex、条件変数、TLS、切り離し、セマフォ、時間切れ、
 *      pthread_kill、同時の malloc/mmap、眠りの長さ、絶対時刻の眠り、CPU 数、
 *      眠っているスレッドへのシグナル）がすべて "THR ok"
 *   2. 先頭が pthread_exit したあと、別のスレッドの exit(7) でグループ全体が終わる（終了コード 7）。
 *      永久に眠っているスレッドも終わる
 *   3. 終わったあと、プロセスの表が空になり、ページ・ソケットがすべて返っている
 *   thrtest.elf がディスクにないときは SKIP。
 *
 * 合格の目印: [M42] PASS
 */
#include <stdint.h>
#include <stddef.h>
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

static int check(int ok, const char *what)
{
    uart_puts(ok ? "[M42] OK   " : "[M42] NG   ");
    uart_puts(what);
    uart_puts("\r\n");
    return ok;
}

static int contains(const char *hay, const char *needle)
{
    const char *h;
    for (h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b && *a == *b) {
            a++;
            b++;
        }
        if (*b == 0) {
            return 1;
        }
    }
    return 0;
}

int m42_run_thread_test(void)
{
    static const char *const argv[] = { "thrtest.elf", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "TERM=vt100", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    const char *out;
    int free0 = rv_page_free_count();
    int us0 = rv_usock_count();
    long r;
    int pass = 1;
    int i;
    static const char *const items[] = {
        "THR ok 1:", "THR ok 2:", "THR ok 3:", "THR ok 4:", "THR ok 5:",
        "THR ok 6:", "THR ok 7:", "THR ok 8:", "THR ok 9:", "THR ok 10:",
        "THR ok 11:", "THR ok 12:", "THR ok 13:", "THR ok 14:", "THR ok 15:",
    };

    uart_puts("\r\n[M42] thread test\r\n");
    if (tarfs_find("thrtest.elf", &f) != 1) {
        uart_puts("[M42] SKIP (no thrtest.elf)\r\n");
        return 1;
    }
    p = rv_linux_load_path("thrtest.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[M42] load failed\r\n[M42] FAIL\r\n");
        return 0;
    }
    rv_console_set_test_input("");
    rv_console_capture(1);
    r = rv_linux_run_process(p);
    rv_console_capture(0);
    rv_console_set_test_input(0);
    out = rv_console_captured();

    for (i = 0; i < 15; i++) {
        pass &= check(contains(out, items[i]), items[i]);
    }
    pass &= check(contains(out, "THRTEST done fails=0") && r == 7,
                  "exit(7) from another thread ends the whole group with code 7");
    pass &= check(rv_linux_proc_count() == 0 && rv_usock_count() == us0 && rv_page_free_count() == free0,
                  "process table empty, sockets and pages returned");
    if (!pass) {
        uart_puts("[M42] exit status / output:\r\n");
        uart_puts(out);
        uart_puts("\r\n");
    }
    uart_puts(pass ? "[M42] PASS\r\n" : "[M42] FAIL\r\n");
    return pass;
}
