#!/usr/bin/env python3
"""tools/telephony_test.py — kernel/telephony/telephony.c を、tools/modem_sim.py の疑似モデムにつないで試す

C の本体を、パソコン用の共有ライブラリとして作り（cc が要る）、Python から呼ぶ。
時計は手で進める（実際には待たない）。9.5.1 の表の動きと、9.5.2 の緊急通報の経路を確かめる。
使い方: python3 tools/telephony_test.py       （成功なら終了コード 0）
"""
import ctypes
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import modem_sim  # noqa: E402

TICK = 0.008
STATES = ["idle", "dialing", "alerting", "active", "incoming", "ended"]
REASONS = ["none", "local", "remote", "busy", "noanswer", "noservice", "simlock", "nosim", "error", "timeout"]

WRITE_FN = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint8), ctypes.c_int)
EVENT_FN = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_char_p)


def build():
    d = tempfile.mkdtemp(prefix="teltest-")
    so = os.path.join(d, "libtel.so")
    src = os.path.join(ROOT, "kernel", "telephony", "telephony.c")
    subprocess.check_call(["cc", "-std=c99", "-Wall", "-Wextra", "-O1", "-fPIC", "-shared", "-o", so, src])
    return ctypes.CDLL(so)


class Rig:
    """C の本体（tel）と疑似モデムを、手で進める時計でつなぐ。"""

    def __init__(self, lib, **modem_opts):
        self.lib = lib
        lib.tel_sizeof.restype = ctypes.c_size_t
        lib.tel_state.restype = ctypes.c_int
        lib.tel_reason.restype = ctypes.c_int
        lib.tel_last_reason.restype = ctypes.c_int
        lib.tel_number.restype = ctypes.c_char_p
        lib.tel_sim_ok.restype = ctypes.c_int
        lib.tel_reg_ok.restype = ctypes.c_int
        lib.tel_dial.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        for f in ("tel_answer", "tel_hangup", "tel_tick"):
            getattr(lib, f).argtypes = [ctypes.c_void_p]
        lib.tel_rx.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        self.clock = [1000.0]
        self.to_modem = bytearray()
        self.to_tel = bytearray()
        self.events = []
        self.cut = False                    # True なら、モデムが黙る

        def w(ctx, p, n):
            self.to_modem.extend(bytes(p[i] for i in range(n)))
            return n

        def ev(ctx, st, r, num):
            self.events.append((STATES[st], REASONS[r], (num or b"").decode()))

        self._w = WRITE_FN(w)
        self._ev = EVENT_FN(ev)
        self.buf = ctypes.create_string_buffer(lib.tel_sizeof())
        self.t = ctypes.cast(self.buf, ctypes.c_void_p)
        lib.tel_init.argtypes = [ctypes.c_void_p, WRITE_FN, EVENT_FN, ctypes.c_void_p]
        lib.tel_init(self.t, self._w, self._ev, None)
        self.modem = modem_sim.Modem(self.to_tel.extend, **modem_opts)
        self.modem.now = lambda: self.clock[0]

    def step(self, ticks=1):
        for _ in range(ticks):
            self.clock[0] += TICK
            self.modem.tick()
            self.lib.tel_tick(self.t)
            for _ in range(8):              # 双方向の受け渡しが落ち着くまで
                if self.to_modem and not self.cut:
                    data = bytes(self.to_modem)
                    self.to_modem.clear()
                    self.modem.feed(data)
                elif self.to_modem:
                    self.to_modem.clear()
                if self.to_tel:
                    data = bytes(self.to_tel)
                    self.to_tel.clear()
                    self.lib.tel_rx(self.t, data, len(data))
                if not self.to_modem and not self.to_tel:
                    break

    def secs(self, s):
        self.step(int(s / TICK))

    def until(self, state, limit=10.0):
        n = int(limit / TICK)
        while n > 0 and self.state() != state:
            self.step()
            n -= 1
        return self.state() == state

    def state(self):
        return STATES[self.lib.tel_state(self.t)]

    def reason(self):
        return REASONS[self.lib.tel_reason(self.t)]

    def last_reason(self):
        return REASONS[self.lib.tel_last_reason(self.t)]

    def number(self):
        return self.lib.tel_number(self.t).decode()

    def dial(self, n):
        return self.lib.tel_dial(self.t, n.encode())

    def answer(self):
        return self.lib.tel_answer(self.t)

    def hangup(self):
        return self.lib.tel_hangup(self.t)


fails = []


def check(name, cond):
    print(("ok   " if cond else "FAIL ") + name)
    if not cond:
        fails.append(name)


def main():
    lib = build()

    # 起動（ATE0・CLIP・CPIN・CREG）
    r = Rig(lib)
    r.secs(1)
    check("起動で SIM と在圏が分かる", lib.tel_sim_ok(r.t) == 1 and lib.tel_reg_ok(r.t) == 1)
    check("起動後は待機", r.state() == "idle")

    # 発信 → 相手が出る → 自分で切る
    check("発信を受け付ける", r.dial("0312345678") == 0)
    check("すぐ発信中", r.state() == "dialing")
    check("通話中になる", r.until("active", 6.0))
    check("通話中は番号を覚えている", r.number() == "0312345678")
    check("通話中に別の通常発信は拒否", r.dial("0399999999") == -2)
    check("切ると、すぐ ended / local", r.hangup() == 0 and r.state() == "ended" and r.reason() == "local")
    r.secs(1)
    check("モデム側の通話も消える", r.modem.call is None)
    check("しばらくすると待機に戻る", r.until("idle", 4.0))
    check("待機に戻っても、直前の理由は残る", r.last_reason() == "local")

    # 話中
    r = Rig(lib, remote="busy")
    r.secs(1)
    r.dial("0312345678")
    check("話中で ended / busy", r.until("ended", 8.0) and r.reason() == "busy")

    # 応答なし
    r = Rig(lib, remote="noanswer")
    r.secs(1)
    r.dial("0312345678")
    check("応答なしで ended / noanswer", r.until("ended", 10.0) and r.reason() == "noanswer")

    # 相手が切る（NO CARRIER の通知あり）
    r = Rig(lib, remote="reject")
    r.secs(1)
    r.dial("0312345678")
    check("切られて ended / remote", r.until("ended", 8.0) and r.reason() == "remote")

    # 通知なしで切れる（一覧から消える）
    r = Rig(lib)
    r.secs(1)
    r.dial("0312345678")
    r.until("active", 6.0)
    r.modem.call = None
    check("通知なしで切れても、一覧の確認で ended / remote", r.until("ended", 3.0) and r.reason() == "remote")

    # 着信 → 応答 → 相手が切る
    r = Rig(lib)
    r.secs(1)
    r.modem.incoming("09012345678")
    check("着信で incoming", r.until("incoming", 3.0))
    r.secs(0.5)
    check("着信の番号が分かる", r.number() == "09012345678")
    check("応答を受け付ける", r.answer() == 0)
    check("応答すると active", r.until("active", 3.0))
    r.modem.remote_hangup()
    check("相手が切ると ended / remote", r.until("ended", 3.0) and r.reason() == "remote")
    check("着信中でないときの応答は拒否", r.answer() == -2)

    # 着信に応答しない → 相手があきらめる
    r = Rig(lib)
    r.secs(1)
    r.modem.incoming("09012345678")
    r.until("incoming", 3.0)
    check("応答しないと、相手があきらめて ended", r.until("ended", 12.0))

    # SIM の PIN 待ち・圏外
    r = Rig(lib, sim="pin")
    r.secs(1)
    check("PIN 待ちが分かる", lib.tel_sim_ok(r.t) == 0)
    r.dial("0312345678")
    check("PIN 待ちで通常の発信は ended / simlock", r.until("ended", 3.0) and r.reason() == "simlock")
    r.until("idle", 4.0)
    check("PIN 待ちでも 110 は通る（止めない）", r.dial("110") == 0 and r.until("active", 6.0))
    r.hangup()
    r.until("idle", 4.0)

    r = Rig(lib, reg=False)
    r.secs(1)
    check("圏外が分かる", lib.tel_reg_ok(r.t) == 0)
    r.dial("0312345678")
    check("圏外で通常の発信は ended / noservice", r.until("ended", 3.0) and r.reason() == "noservice")
    r.until("idle", 4.0)
    check("圏外でも 118 は通る", r.dial("118") == 0 and r.until("active", 6.0))
    r.hangup()
    r.until("idle", 4.0)
    check("184 付きの 119 も通る", r.dial("184119") == 0 and r.until("active", 6.0))

    r = Rig(lib, sim="none")
    r.secs(1)
    r.dial("0312345678")
    check("SIM なしで ended / nosim", r.until("ended", 3.0) and r.reason() == "nosim")

    # 通話中に緊急通報: 今の通話を切って、先頭で通す
    r = Rig(lib)
    r.secs(1)
    r.dial("0312345678")
    r.until("active", 6.0)
    check("通話中に 110 を受け付ける", r.dial("110") == 0)
    ok = r.until("active", 6.0) and r.number() == "110"
    check("110 の通話になる（元の通話は切れる）", ok and r.modem.call and r.modem.call["num"] == "110")

    # 命令の待ち行列が詰まっていても、緊急通報は通る
    r = Rig(lib)
    r.cut = True                                # モデムが黙っている（起動の命令が未完で詰まる）
    r.secs(0.2)
    r.cut = False
    check("緊急通報の発信を受け付ける（詰まり中）", r.dial("119") == 0)
    r.secs(0.5)
    check("詰まっていた命令を見切って、0.5 秒以内にモデムへ 119 が届く", bool(r.modem.call) and r.modem.call["num"] == "119")
    check("そのまま 119 がつながる", r.until("active", 4.0) and r.number() == "119")
    check("捨てた起動の命令は、あとで送り直される", (r.secs(1), lib.tel_sim_ok(r.t) == 1 and lib.tel_reg_ok(r.t) == 1)[1])

    # 答えが来ない
    r = Rig(lib)
    r.secs(1)
    r.cut = True
    r.dial("0312345678")
    check("モデムが黙ると、5 秒で ended / timeout", r.until("ended", 8.0) and r.reason() == "timeout")

    # 入力の検査
    r = Rig(lib)
    r.secs(1)
    check("番号が空は拒否", r.dial("") == -1)
    check("変な文字は拒否", r.dial("03-1234") == -1)
    check("長すぎる番号は拒否", r.dial("1" * 40) == -1)
    check("通話がないのに切る操作は拒否", r.hangup() == -2)
    check("緊急かどうかの判定", lib.tel_is_emergency(b"110") == 1 and lib.tel_is_emergency(b"1100") == 0
          and lib.tel_is_emergency(b"186118") == 1 and lib.tel_is_emergency(b"0312345678") == 0)

    print("失敗: %d" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
