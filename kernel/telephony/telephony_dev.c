/* kernel/telephony/telephony_dev.c — /dev/tel の中身（シェルから通話を操作する）
 *
 *   読む:   1 行 "state=<状態> reason=<理由> last=<直前の理由> num=<番号> sim=0|1 reg=0|1"
 *   書く:   "dial <番号>" / "answer" / "hangup"（改行はあってもなくてもよい）
 *   権限の確認（root だけ・ネットワーク経由は不可）は呼ぶ側（linux_fs.c）でする。
 *   tel_* は usb_task からも呼ばれるので、ここでは割り込みを止めて呼ぶ（firmata.c と同じ書き方）。
 *   MODEM=1 のときだけビルドする。
 */
#include <stdint.h>
#include <stddef.h>
#include <rv_priv.h>
#include "telephony.h"

#define LOCK(st)   ((st) = RV_IRQ_SAVE())
#define UNLOCK(st) RV_IRQ_RESTORE(st)

extern tel_t *telephony_get(void);

static size_t put(char *b, size_t n, size_t max, const char *s)
{
    while (*s && n + 1 < max) {
        b[n++] = *s++;
    }
    return n;
}

/* 1 行を作って返す。off が 0 のときだけ中身がある（cat が終わるように、2 回目は 0） */
long telephony_dev_read(uint64_t *off, char *buf, size_t len)
{
    char line[160];
    size_t n = 0, m;
    tel_t *t = telephony_get();
    unsigned long st;

    if (*off != 0) {
        return 0;
    }
    LOCK(st);
    n = put(line, n, sizeof(line), "state=");
    n = put(line, n, sizeof(line), tel_state_name(tel_state(t)));
    n = put(line, n, sizeof(line), " reason=");
    n = put(line, n, sizeof(line), tel_reason_name(tel_reason(t)));
    n = put(line, n, sizeof(line), " last=");
    n = put(line, n, sizeof(line), tel_reason_name(tel_last_reason(t)));
    n = put(line, n, sizeof(line), " num=");
    n = put(line, n, sizeof(line), tel_number(t));
    n = put(line, n, sizeof(line), tel_sim_ok(t) ? " sim=1" : " sim=0");
    n = put(line, n, sizeof(line), tel_reg_ok(t) ? " reg=1" : " reg=0");
    UNLOCK(st);
    n = put(line, n, sizeof(line), "\n");
    m = n < len ? n : len;
    for (size_t i = 0; i < m; i++) {
        buf[i] = line[i];
    }
    *off = m;
    return (long)m;
}

static int is_word(const char *p, size_t n, const char *w)
{
    size_t i = 0;
    while (w[i]) {
        if (i >= n || p[i] != w[i]) {
            return 0;
        }
        i++;
    }
    return i == n;
}

/* 戻り値: 成功なら書いた長さ、負ならエラー（-EINVAL=22 / -EBUSY=16 / -EAGAIN=11） */
long telephony_dev_write(const char *buf, size_t len)
{
    char num[40];
    size_t a = 0, b = len, w;
    int r;
    unsigned long st;
    tel_t *t = telephony_get();

    while (a < b && (buf[a] == ' ' || buf[a] == '\t')) {
        a++;
    }
    while (b > a && (buf[b - 1] == '\n' || buf[b - 1] == '\r' || buf[b - 1] == ' ' || buf[b - 1] == '\t')) {
        b--;
    }
    if (a >= b) {
        return (long)len;           /* 改行だけ・空白だけの書き込みは何もしない（echo が分けて書く） */
    }
    for (w = a; w < b && buf[w] != ' ' && buf[w] != '\t'; w++) {
    }
    if (is_word(buf + a, w - a, "dial")) {
        size_t s = w, k = 0;
        while (s < b && (buf[s] == ' ' || buf[s] == '\t')) {
            s++;
        }
        if (s >= b || b - s >= sizeof(num)) {
            return -22;
        }
        while (s < b) {
            num[k++] = buf[s++];
        }
        num[k] = 0;
        LOCK(st);
        r = tel_dial(t, num);
        UNLOCK(st);
    } else if (is_word(buf + a, b - a, "answer")) {
        LOCK(st);
        r = tel_answer(t);
        UNLOCK(st);
    } else if (is_word(buf + a, b - a, "hangup")) {
        LOCK(st);
        r = tel_hangup(t);
        UNLOCK(st);
    } else {
        return -22;
    }
    if (r == 0) {
        return (long)len;
    }
    return r == -1 ? -22 : (r == -2 ? -16 : -11);
}
