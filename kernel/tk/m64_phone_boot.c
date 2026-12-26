/* kernel/tk/m64_phone_boot.c — 試験を飛ばして、縦長の「スマートフォン」の画面で起動する（make -f Makefile.a64 run PHONE=1 GUI=1）
 *   tzcomp --phone --launch: 画面を合成する tzcomp が、起動役 tzlauncher（ホーム → アプリ → ホーム）を動かす。
 *   QEMU の窓の中をマウスで押すと、指で押したことになる。ESC で終わる。 */
#include <stdint.h>
#include <stddef.h>
#include "../fs/tarfs.h"
#include "../gui/desktop.h"

extern void uart_puts(const char *s);
extern int virtio_gpu_present(void);
struct rv_uproc;
extern struct rv_uproc *rv_linux_load_path(const char *path, const char *const argv[],
                                           const char *const envp[], long *err);
extern long rv_linux_run_process(struct rv_uproc *p);
extern void rv_poweroff(int pass);
extern void rv_console_set_test_input(const char *s);

void phone_main(void)
{
    static const char *const argv[] = { "tzcomp", "--phone", "--launch", 0 };
    static const char *const envp[] = { "HOME=/", "PATH=/bin:/", "XDG_RUNTIME_DIR=/tmp", 0 };
    struct tarfs_file f;
    struct rv_uproc *p;
    long r;

    uart_puts("\r\n[phone] starting the phone screen (360x640 in the QEMU window). Press ESC to quit.\r\n");
    if (tarfs_find("tzcomp.elf", &f) != 1 || !virtio_gpu_present() || !desktop_running()) {
        uart_puts("[phone] no tzcomp.elf, or no virtio-gpu / desktop\r\n");
        rv_poweroff(0);
        return;
    }
    p = rv_linux_load_path("tzcomp.elf", argv, envp, &r);
    if (p == NULL) {
        uart_puts("[phone] load failed\r\n");
        rv_poweroff(0);
        return;
    }
    rv_console_set_test_input("");              /* 標準入力は空（端末の入力を待たない） */
    r = rv_linux_run_process(p);
    uart_puts("[phone] bye\r\n");
    rv_poweroff(r == 0);
}
