/* kernel/telephony/telephony.h — 通話の状態管理と、AT コマンドの行の読み書き（USB に依存しない）
 *
 *   設計は docs/dev/Tamazusa_Xperia1II移植.ja.md の 9.5.1〜9.5.3。
 *   相手（モデム）への送信は write の関数、モデムからの受信は tel_rx、時間は tel_tick（8 ミリ秒ごと）で受ける。
 *   待たない。送る命令は小さな待ち行列に積み、1 つずつ送って、答え（OK・ERROR）を待つ。
 *   メモリは確保しない。標準ライブラリも使わない。
 *
 *   緊急通報（110・118・119。前に 184・186 が付いてもよい）は、最優先で通す。
 *   発信の前に SIM や在圏を調べて止めることはしない（モジュールが答える）。待ち行列の先頭に入れる。
 *   これは「止めない作り」であり、実際の回線で通ることの確認ではない。
 */
#ifndef TELEPHONY_H
#define TELEPHONY_H

#include <stdint.h>
#include <stddef.h>

#define TEL_TICK_MS   8

#define TEL_NUM_MAX   32
#define TEL_LINE_MAX  96
#define TEL_QN        8
#define TEL_CMD_MAX   48

typedef enum {
    TEL_IDLE = 0,       /* 待機 */
    TEL_DIALING,        /* 発信中 */
    TEL_ALERTING,       /* 相手を呼び出し中 */
    TEL_ACTIVE,         /* 通話中 */
    TEL_INCOMING,       /* 着信中 */
    TEL_ENDED           /* 終わった直後（理由あり）。しばらくすると待機に戻る */
} tel_state_t;

typedef enum {
    TEL_R_NONE = 0,
    TEL_R_LOCAL,        /* 自分で切った */
    TEL_R_REMOTE,       /* 相手が切った */
    TEL_R_BUSY,         /* 話中 */
    TEL_R_NOANSWER,     /* 応答なし */
    TEL_R_NOSERVICE,    /* 圏外・つながらない */
    TEL_R_SIMLOCK,      /* SIM の PIN 待ち */
    TEL_R_NOSIM,        /* SIM がない */
    TEL_R_ERROR,        /* モジュールが拒否した */
    TEL_R_TIMEOUT       /* 答えが来なかった */
} tel_reason_t;

typedef struct tel tel_t;
typedef int  (*tel_write_fn)(void *ctx, const uint8_t *p, int n);
typedef void (*tel_event_fn)(void *ctx, tel_state_t st, tel_reason_t r, const char *num);

struct tel {
    tel_write_fn write;
    tel_event_fn event;
    void *ctx;

    char line[TEL_LINE_MAX];
    int llen;

    char q[TEL_QN][TEL_CMD_MAX];
    int qh, qn;
    char cur[TEL_CMD_MAX];
    int busy, cur_wait;

    tel_state_t state;
    tel_reason_t reason;
    tel_reason_t last_reason;
    char num[TEL_NUM_MAX];

    int init_stage;
    int sim_ok, reg_ok;
    int poll_wait, grace, end_wait, clcc_seen;
    int emg;                    /* 緊急通報の発信が、まだ送られていない */
};

void tel_init(tel_t *t, tel_write_fn write, tel_event_fn event, void *ctx);
void tel_rx(tel_t *t, const uint8_t *p, int n);
void tel_tick(tel_t *t);

/* 戻り値: 0 受け付けた / -1 番号が正しくない / -2 今は発信できない（通話中など）/ -3 待ち行列がいっぱい */
int tel_dial(tel_t *t, const char *num);
int tel_answer(tel_t *t);       /* 0 / -2 着信中ではない / -3 */
int tel_hangup(tel_t *t);       /* 0 / -2 切る通話がない / -3 */

int tel_is_emergency(const char *num);

tel_state_t tel_state(const tel_t *t);
tel_reason_t tel_reason(const tel_t *t);        /* 終わった理由（終わった直後のみ。待機に戻ると TEL_R_NONE） */
tel_reason_t tel_last_reason(const tel_t *t);   /* 直前に終わった理由（待機に戻っても残る） */
const char *tel_number(const tel_t *t);
int tel_sim_ok(const tel_t *t);
int tel_reg_ok(const tel_t *t);
const char *tel_state_name(tel_state_t s);
const char *tel_reason_name(tel_reason_t r);
size_t tel_sizeof(void);

#endif
