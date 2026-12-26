/* kernel/telephony/telephony.c — 通話の状態管理と、AT コマンドの行の読み書き
 *
 *   使い方と決まりは telephony.h。9.5.1 の表（状態と AT の対応）のとおりに動く。
 *   状態の確かめは、通話中だけ 0.5 秒ごとに AT+CLCC で行う（応答の取りこぼしや、通知なしで切れた場合のため）。
 */
#include "telephony.h"

#define CMD_TIMEOUT_TICKS   625     /* 5 秒 */
#define POLL_TICKS          62      /* 0.5 秒 */
#define GRACE_TICKS         250     /* 発信が受け付けられてから 2 秒は、一覧に通話がなくても切れたとは見なさない */
#define END_TICKS           250     /* 終わった状態を見せておく 2 秒 */
#define EMG_PREEMPT_TICKS   25      /* 緊急通報の発信のために、答えの来ない命令を見切るまで（0.2 秒） */

/* ---- 小さな文字列の道具（標準ライブラリを使わない） ---- */
static int slen(const char *s)
{
    int n = 0;
    while (s[n]) {
        n++;
    }
    return n;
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

static int has(const char *s, const char *p)
{
    for (; *s; s++) {
        if (starts(s, p)) {
            return 1;
        }
    }
    return 0;
}

static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void scopy(char *d, int max, const char *s)
{
    int i = 0;
    while (s[i] && i < max - 1) {
        d[i] = s[i];
        i++;
    }
    d[i] = 0;
}

static int valid_number(const char *n)
{
    int i, len = slen(n);
    if (len < 1 || len >= TEL_NUM_MAX) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        char c = n[i];
        if (!((c >= '0' && c <= '9') || c == '*' || c == '#' || c == '+')) {
            return 0;
        }
    }
    return 1;
}

int tel_is_emergency(const char *num)
{
    if (starts(num, "184") || starts(num, "186")) {
        num += 3;
    }
    return seq(num, "110") || seq(num, "118") || seq(num, "119");
}

/* ---- 状態の変更 ---- */
static int in_call(const tel_t *t)
{
    return t->state == TEL_DIALING || t->state == TEL_ALERTING || t->state == TEL_ACTIVE || t->state == TEL_INCOMING;
}

static void set_state(tel_t *t, tel_state_t st, tel_reason_t r)
{
    if (st == t->state && r == t->reason) {
        return;
    }
    t->state = st;
    t->reason = r;
    if (st == TEL_ENDED) {
        t->last_reason = r;
        t->end_wait = END_TICKS;
    }
    if (st == TEL_IDLE) {
        t->num[0] = 0;
    }
    if (t->event) {
        t->event(t->ctx, st, r, t->num);
    }
}

/* ---- 命令の待ち行列 ---- */
static int enqueue(tel_t *t, const char *cmd, int front)
{
    int slot;
    if (t->qn >= TEL_QN || slen(cmd) >= TEL_CMD_MAX) {
        return -1;
    }
    if (front) {
        t->qh = (t->qh + TEL_QN - 1) % TEL_QN;
        slot = t->qh;
    } else {
        slot = (t->qh + t->qn) % TEL_QN;
    }
    scopy(t->q[slot], TEL_CMD_MAX, cmd);
    t->qn++;
    return 0;
}

static void pump(tel_t *t)
{
    int n;
    if (t->busy || t->qn == 0) {
        return;
    }
    scopy(t->cur, TEL_CMD_MAX, t->q[t->qh]);
    t->qh = (t->qh + 1) % TEL_QN;
    t->qn--;
    n = slen(t->cur);
    t->cur[n] = '\r';                       /* 送る文字は cur の長さ + 1 */
    if (t->write) {
        t->write(t->ctx, (const uint8_t *)t->cur, n + 1);
    }
    t->cur[n] = 0;
    t->busy = 1;
    t->cur_wait = 0;
    if (seq(t->cur, "AT+CLCC")) {
        t->clcc_seen = 0;
    }
    if (starts(t->cur, "ATD")) {
        t->emg = 0;
    }
}

/* ---- 受けた行の扱い ---- */
static void cmd_ok(tel_t *t)
{
    const char *c = t->cur;
    t->busy = 0;
    if (starts(c, "ATD")) {
        t->grace = GRACE_TICKS;
        t->poll_wait = POLL_TICKS;          /* すぐ一覧を確かめる */
    } else if (seq(c, "ATA")) {
        if (t->state == TEL_INCOMING) {
            set_state(t, TEL_ACTIVE, TEL_R_NONE);
        }
    } else if (seq(c, "AT+CLCC")) {
        if (!t->clcc_seen && t->grace <= 0 && in_call(t)) {
            set_state(t, TEL_ENDED, TEL_R_REMOTE);      /* 通知なしで切れた */
        }
    }
}

static void cmd_fail(tel_t *t, const char *line, tel_reason_t timeout)
{
    const char *c = t->cur;
    t->busy = 0;
    if (starts(c, "ATD")) {
        tel_reason_t r = TEL_R_ERROR;
        if (timeout) {
            r = timeout;
        } else if (has(line, "SIM PIN")) {
            r = TEL_R_SIMLOCK;
        } else if (has(line, "SIM not inserted")) {
            r = TEL_R_NOSIM;
        }
        if (in_call(t)) {
            set_state(t, TEL_ENDED, r);
        }
    } else if (seq(c, "ATA")) {
        if (t->state == TEL_INCOMING) {
            set_state(t, TEL_ENDED, timeout ? timeout : TEL_R_ERROR);
        }
    } else if (starts(c, "AT+CPIN")) {
        t->sim_ok = 0;
    }
}

static int parse_int(const char **p)
{
    int v = 0, any = 0;
    while (**p == ' ') {
        (*p)++;
    }
    while (**p >= '0' && **p <= '9') {
        v = v * 10 + (**p - '0');
        (*p)++;
        any = 1;
    }
    return any ? v : -1;
}

static void quoted(const char *s, char *out, int max)
{
    int i = 0;
    out[0] = 0;
    while (*s && *s != '"') {
        s++;
    }
    if (*s != '"') {
        return;
    }
    s++;
    while (*s && *s != '"' && i < max - 1) {
        out[i++] = *s++;
    }
    out[i] = 0;
}

static void on_clcc(tel_t *t, const char *line)
{
    const char *p = line + 6;
    int id, dir, stat;
    id = parse_int(&p);
    if (*p == ',') { p++; }
    dir = parse_int(&p);
    if (*p == ',') { p++; }
    stat = parse_int(&p);
    (void)id;
    if (stat < 0 || dir < 0) {
        return;
    }
    t->clcc_seen = 1;
    if (!in_call(t)) {
        return;
    }
    {
        char n[TEL_NUM_MAX];
        quoted(line, n, TEL_NUM_MAX);
        if (n[0] && !seq(n, t->num)) {
            scopy(t->num, TEL_NUM_MAX, n);
        }
    }
    if (stat == 0) {
        set_state(t, TEL_ACTIVE, TEL_R_NONE);
    } else if (stat == 3) {
        set_state(t, TEL_ALERTING, TEL_R_NONE);
    } else if (stat == 4) {
        set_state(t, TEL_INCOMING, TEL_R_NONE);
    } else if (stat == 2) {
        set_state(t, TEL_DIALING, TEL_R_NONE);
    }
}

static void on_line(tel_t *t, const char *line)
{
    if (!line[0]) {
        return;
    }
    if (seq(line, "OK")) {
        if (t->busy) {
            cmd_ok(t);
        }
    } else if (seq(line, "ERROR") || starts(line, "+CME ERROR") || starts(line, "+CMS ERROR")) {
        if (t->busy) {
            cmd_fail(t, line, TEL_R_NONE);
        }
    } else if (seq(line, "RING")) {
        if (t->state == TEL_IDLE || t->state == TEL_ENDED) {
            t->num[0] = 0;
            set_state(t, TEL_INCOMING, TEL_R_NONE);
        }
    } else if (starts(line, "+CLIP:")) {
        char n[TEL_NUM_MAX];
        quoted(line, n, TEL_NUM_MAX);
        if (t->state == TEL_IDLE || t->state == TEL_ENDED) {
            set_state(t, TEL_INCOMING, TEL_R_NONE);
        }
        if (t->state == TEL_INCOMING && n[0]) {
            int changed = !seq(n, t->num);
            scopy(t->num, TEL_NUM_MAX, n);
            if (changed && t->event) {
                t->event(t->ctx, t->state, t->reason, t->num);
            }
        }
    } else if (seq(line, "NO CARRIER")) {
        if (t->busy && starts(t->cur, "ATD")) {
            t->busy = 0;
            if (in_call(t)) {
                set_state(t, TEL_ENDED, TEL_R_NOSERVICE);
            }
        } else if (in_call(t)) {
            set_state(t, TEL_ENDED, TEL_R_REMOTE);
        }
    } else if (seq(line, "BUSY")) {
        if (t->busy && starts(t->cur, "ATD")) {
            t->busy = 0;
        }
        if (in_call(t)) {
            set_state(t, TEL_ENDED, TEL_R_BUSY);
        }
    } else if (seq(line, "NO ANSWER")) {
        if (t->busy && starts(t->cur, "ATD")) {
            t->busy = 0;
        }
        if (in_call(t)) {
            set_state(t, TEL_ENDED, TEL_R_NOANSWER);
        }
    } else if (starts(line, "+CLCC:")) {
        on_clcc(t, line);
    } else if (starts(line, "+CPIN:")) {
        t->sim_ok = has(line, "READY");
    } else if (starts(line, "+CREG:") || starts(line, "+CEREG:")) {
        const char *p = line;
        int n1, stat;
        while (*p && *p != ':') {
            p++;
        }
        p++;
        n1 = parse_int(&p);
        (void)n1;
        if (*p == ',') { p++; }
        stat = parse_int(&p);
        t->reg_ok = (stat == 1 || stat == 5);
    }
}

void tel_rx(tel_t *t, const uint8_t *p, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        uint8_t c = p[i];
        if (c == '\r' || c == '\n') {
            if (t->llen > 0) {
                t->line[t->llen] = 0;
                on_line(t, t->line);
                t->llen = 0;
            }
        } else if (t->llen < TEL_LINE_MAX - 1) {
            t->line[t->llen++] = (char)c;
        } else {
            t->llen = 0;                    /* 長すぎる行は捨てる */
        }
    }
}

void tel_tick(tel_t *t)
{
    if (t->init_stage == 0) {
        enqueue(t, "ATE0", 0);
        enqueue(t, "AT+CLIP=1", 0);
        enqueue(t, "AT+CPIN?", 0);
        enqueue(t, "AT+CREG?", 0);
        t->init_stage = 1;
    }
    if (t->grace > 0) {
        t->grace--;
    }
    if (t->busy) {
        if (++t->cur_wait > CMD_TIMEOUT_TICKS) {
            cmd_fail(t, "", TEL_R_TIMEOUT);
        } else if (t->emg && t->cur_wait >= EMG_PREEMPT_TICKS && !seq(t->cur, "AT+CHUP")) {
            /* 緊急通報の発信を待たせている命令を、見切る。あとで遅れて OK が来ると、次の命令の答えと取り違える
               ことがあるが、2 秒の猶予（grace）の間は、一覧になくても切れたとは見なさないので、通話は壊れない */
            t->busy = 0;
        }
    }
    if (t->state == TEL_ENDED) {
        if (--t->end_wait <= 0) {
            set_state(t, TEL_IDLE, TEL_R_NONE);
        }
    }
    if (in_call(t) && !t->busy && t->qn == 0) {
        if (++t->poll_wait >= POLL_TICKS) {
            t->poll_wait = 0;
            enqueue(t, "AT+CLCC", 0);
        }
    }
    pump(t);
}

void tel_init(tel_t *t, tel_write_fn write, tel_event_fn event, void *ctx)
{
    char *b = (char *)t;
    size_t i;
    for (i = 0; i < sizeof(*t); i++) {
        b[i] = 0;
    }
    t->write = write;
    t->event = event;
    t->ctx = ctx;
}

/* ---- 操作 ---- */
int tel_dial(tel_t *t, const char *num)
{
    char cmd[TEL_CMD_MAX];
    int emg, n;
    if (!valid_number(num)) {
        return -1;
    }
    emg = tel_is_emergency(num);
    n = slen(num);
    cmd[0] = 'A'; cmd[1] = 'T'; cmd[2] = 'D';
    scopy(cmd + 3, TEL_CMD_MAX - 4, num);
    cmd[3 + n] = ';';
    cmd[4 + n] = 0;
    if (emg) {
        /* 緊急通報: 待ちの命令を全部捨てて、（通話中なら切ってから）発信を先頭に入れる。
           捨てた起動の命令は、あとでもう一度送る。 */
        t->qn = 0;
        t->qh = 0;
        if (in_call(t)) {
            enqueue(t, "AT+CHUP", 0);
        }
        enqueue(t, cmd, 0);
        t->emg = 1;
        t->init_stage = 0;
    } else if (in_call(t)) {
        return -2;
    } else if (enqueue(t, cmd, 0) < 0) {
        return -3;
    }
    scopy(t->num, TEL_NUM_MAX, num);
    t->state = TEL_IDLE;                    /* 同じ状態への変更と見なされないように */
    t->poll_wait = 0;
    t->grace = GRACE_TICKS;
    set_state(t, TEL_DIALING, TEL_R_NONE);
    return 0;
}

int tel_answer(tel_t *t)
{
    if (t->state != TEL_INCOMING) {
        return -2;
    }
    return enqueue(t, "ATA", 1) < 0 ? -3 : 0;
}

int tel_hangup(tel_t *t)
{
    if (!in_call(t)) {
        return -2;
    }
    if (enqueue(t, "AT+CHUP", 1) < 0) {
        return -3;
    }
    set_state(t, TEL_ENDED, TEL_R_LOCAL);
    return 0;
}

/* ---- 読み出し ---- */
tel_state_t tel_state(const tel_t *t) { return t->state; }
tel_reason_t tel_reason(const tel_t *t) { return t->reason; }
tel_reason_t tel_last_reason(const tel_t *t) { return t->last_reason; }
const char *tel_number(const tel_t *t) { return t->num; }
int tel_sim_ok(const tel_t *t) { return t->sim_ok; }
int tel_reg_ok(const tel_t *t) { return t->reg_ok; }
size_t tel_sizeof(void) { return sizeof(tel_t); }

const char *tel_state_name(tel_state_t s)
{
    switch (s) {
    case TEL_IDLE:     return "idle";
    case TEL_DIALING:  return "dialing";
    case TEL_ALERTING: return "alerting";
    case TEL_ACTIVE:   return "active";
    case TEL_INCOMING: return "incoming";
    case TEL_ENDED:    return "ended";
    }
    return "?";
}

const char *tel_reason_name(tel_reason_t r)
{
    switch (r) {
    case TEL_R_NONE:      return "none";
    case TEL_R_LOCAL:     return "local";
    case TEL_R_REMOTE:    return "remote";
    case TEL_R_BUSY:      return "busy";
    case TEL_R_NOANSWER:  return "noanswer";
    case TEL_R_NOSERVICE: return "noservice";
    case TEL_R_SIMLOCK:   return "simlock";
    case TEL_R_NOSIM:     return "nosim";
    case TEL_R_ERROR:     return "error";
    case TEL_R_TIMEOUT:   return "timeout";
    }
    return "?";
}
