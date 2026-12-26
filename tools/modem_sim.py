#!/usr/bin/env python3
"""tools/modem_sim.py — QEMU の usb-serial につなぐ、電話のモデム（AT コマンドで話す）の模擬

firmata_sim.py と同じ作り。QEMU を -chardev socket,path=SOCK,server=on で起こし、このプログラムが SOCK につなぐ。
本物の LTE モジュールの代わりに、通話の AT コマンドの基本形（3GPP TS 27.007 など）に答える。
音声そのものは扱わない（通話の状態の動きだけを確かめる）。モジュールごとの癖（Quectel 独自の応答など）は、まだ入れていない。

答える命令:
  AT / ATE0 / ATE1                 つながりの確認、エコーの切り替え
  AT+CPIN?  AT+CPIN=<pin>          SIM の状態（READY / SIM PIN / SIM がない）。PIN は 0000
  AT+CREG?  AT+CEREG?              在圏か（+CREG: 0,1 / 0,0）
  AT+CLIP=1                        着信時に番号を通知（+CLIP）
  ATD<番号>;                        発信（音声）。すぐ OK。そのあと状態が進む
  ATA                              着信に応答
  ATH  AT+CHUP                     切る
  AT+CLCC                          今の通話の一覧（+CLCC: id,dir,stat,mode,mpty,"番号",type）
状態（stat）: 0 通話中、2 発信中、3 呼出し中、4 着信中。相手が切る・つながらないときは、
  NO CARRIER / BUSY / NO ANSWER が、命令の答えとは別に出る。

緊急通報（110・118・119。前に 184・186 が付いても同じ）:
  設計（docs/dev/Tamazusa_Xperia1II移植.ja.md の 9.5.2）に合わせ、SIM の PIN 待ちや圏外でも、最優先で通す。
  これは「通常の確認で止めない」動作の模擬であり、実際のモジュールや回線で通ることの確認ではない。

相手の動き（環境変数 MODEM_SIM_REMOTE）: answer（出る。既定）/ busy（話中）/ noanswer（出ない）/ reject（切られる）
SIM の状態（MODEM_SIM_SIM）: ready（既定）/ pin / none。在圏（MODEM_SIM_REG）: 1（既定）/ 0
制御用のソケット（第2引数）: 1 行ずつ  ring <番号>  /  hangup  /  sim ready|pin|none  /  reg 0|1

使い方: python3 tools/modem_sim.py build/modem.sock [build/modem.ctl]   （QEMU が閉じたら終わる）
        python3 tools/modem_sim.py --selftest                           （通信なしで動きを確かめる）
"""
import os
import re
import select
import socket
import sys
import time

log = sys.stderr if os.environ.get("MODEM_SIM_LOG") else None

ALERT_AFTER = 0.5       # 発信してから、相手が呼び出し中になるまで（秒）
REMOTE_AFTER = 1.5      # 呼び出し中になってから、相手が出る・話中・切るまで（秒）
NOANSWER_AFTER = 3.0    # 出ないときに、あきらめるまで
RING_EVERY = 1.0        # 着信の RING の間隔
RING_GIVEUP = float(os.environ.get("MODEM_SIM_RING_GIVEUP", "10"))   # 着信に応答しないと、相手があきらめるまで（秒。手で試すときは 60 などにする）
EMERGENCY = ("110", "118", "119")


def say(*a):
    if log:
        print("[modem-sim]", *a, file=log, flush=True)


def is_emergency(num):
    for pre in ("184", "186"):
        if num.startswith(pre):
            num = num[3:]
    return num in EMERGENCY


class Modem:
    def __init__(self, send, sim="ready", reg=True, remote="answer"):
        self.send = send            # send(bytes)
        self.sim = sim              # ready / pin / none
        self.reg = reg
        self.remote = remote
        self.echo = True
        self.clip = False
        self.line = bytearray()
        self.call = None            # {"dir": 0|1, "stat": 0|2|3|4, "num": str, "t": 状態に入った時刻, "emg": bool}
        self.last_ring = 0.0
        self.now = time.time

    # ---- 出力 ----
    def out(self, text):
        self.send(("\r\n" + text + "\r\n").encode())

    def ok(self):
        self.out("OK")

    def error(self, text=None):
        self.out("+CME ERROR: " + text if text else "ERROR")

    # ---- 入力 ----
    def feed(self, data):
        for c in data:
            if self.echo:
                self.send(bytes([c]))
            if c in (0x0D, 0x0A):
                if self.line:
                    line = self.line.decode("ascii", "replace").strip()
                    self.line.clear()
                    if line:
                        self.command(line)
            elif len(self.line) < 256:
                self.line.append(c)

    def command(self, line):
        say("cmd", line)
        up = line.upper()
        if up == "AT":
            self.ok()
        elif up == "ATE0":
            self.echo = False
            self.ok()
        elif up == "ATE1":
            self.echo = True
            self.ok()
        elif up == "AT+CPIN?":
            if self.sim == "ready":
                self.out("+CPIN: READY")
                self.ok()
            elif self.sim == "pin":
                self.out("+CPIN: SIM PIN")
                self.ok()
            else:
                self.error("SIM not inserted")
        elif up.startswith("AT+CPIN="):
            if self.sim == "pin" and up[8:].strip('"') == "0000":
                self.sim = "ready"
                self.ok()
            else:
                self.error("incorrect password")
        elif up in ("AT+CREG?", "AT+CEREG?"):
            self.out("%s: 0,%d" % (up[2:-1], 1 if self.reg else 0))
            self.ok()
        elif up == "AT+CLIP=1":
            self.clip = True
            self.ok()
        elif up == "AT+CLIP=0":
            self.clip = False
            self.ok()
        elif up == "AT+CLCC":
            c = self.call
            if c:
                self.out('+CLCC: 1,%d,%d,0,0,"%s",129' % (c["dir"], c["stat"], c["num"]))
            self.ok()
        elif up.startswith("ATD"):
            self.dial(line[3:])
        elif up == "ATA":
            if self.call and self.call["stat"] == 4:
                self.set_stat(0)
                self.ok()
            else:
                self.out("NO CARRIER")
        elif up in ("ATH", "AT+CHUP"):
            self.call = None
            self.ok()
        else:
            self.error()

    def dial(self, arg):
        if not arg.endswith(";"):       # データ通話は作らない
            self.error()
            return
        num = arg[:-1]
        if not re.fullmatch(r"[0-9*#+]{1,32}", num):
            self.error()
            return
        emg = is_emergency(num)
        if self.call:
            self.error("operation not allowed")
            return
        if not emg:                     # 通常の確認。緊急通報は、ここを通らない
            if self.sim == "none":
                self.error("SIM not inserted")
                return
            if self.sim == "pin":
                self.error("SIM PIN required")
                return
            if not self.reg:
                self.out("NO CARRIER")
                return
        self.call = {"dir": 0, "stat": 2, "num": num, "t": self.now(), "emg": emg}
        self.ok()

    def set_stat(self, stat):
        self.call["stat"] = stat
        self.call["t"] = self.now()

    # ---- 外からの操作 ----
    def incoming(self, num):
        if self.call:
            return
        self.call = {"dir": 1, "stat": 4, "num": num, "t": self.now(), "emg": False}
        self.last_ring = 0.0
        say("incoming", num)

    def remote_hangup(self):
        if self.call:
            self.call = None
            self.out("NO CARRIER")

    # ---- 時間の経過 ----
    def tick(self):
        c = self.call
        if not c:
            return
        t = self.now() - c["t"]
        if c["dir"] == 0:
            if c["stat"] == 2 and t >= ALERT_AFTER:
                self.set_stat(3)
            elif c["stat"] == 3:
                if self.remote == "answer" and t >= REMOTE_AFTER:
                    self.set_stat(0)
                elif self.remote == "busy" and t >= REMOTE_AFTER:
                    self.call = None
                    self.out("BUSY")
                elif self.remote == "reject" and t >= REMOTE_AFTER:
                    self.call = None
                    self.out("NO CARRIER")
                elif self.remote == "noanswer" and t >= NOANSWER_AFTER:
                    self.call = None
                    self.out("NO ANSWER")
        elif c["stat"] == 4:
            if t >= RING_GIVEUP:
                self.call = None
                self.out("NO CARRIER")
            elif self.now() - self.last_ring >= RING_EVERY:
                self.last_ring = self.now()
                self.out("RING")
                if self.clip:
                    self.out('+CLIP: "%s",129' % c["num"])

    def control(self, line):
        w = line.split()
        say("control", line)
        if len(w) == 2 and w[0] == "ring":
            self.incoming(w[1])
        elif w == ["hangup"]:
            self.remote_hangup()
        elif len(w) == 2 and w[0] == "sim" and w[1] in ("ready", "pin", "none"):
            self.sim = w[1]
        elif len(w) == 2 and w[0] == "reg" and w[1] in ("0", "1"):
            self.reg = w[1] == "1"


def connect(path):
    end = time.time() + 120
    while time.time() < end:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            s.connect(path)
            return s
        except OSError:
            s.close()
            time.sleep(0.2)
    return None


def run(sock, ctl_path):
    def send(b):
        try:
            sock.sendall(b)
        except OSError:
            raise SystemExit(0)

    m = Modem(send, sim=os.environ.get("MODEM_SIM_SIM", "ready"),
              reg=os.environ.get("MODEM_SIM_REG", "1") != "0",
              remote=os.environ.get("MODEM_SIM_REMOTE", "answer"))
    srv = None
    clients = {}
    if ctl_path:
        try:
            os.unlink(ctl_path)
        except OSError:
            pass
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(ctl_path)
        srv.listen(4)
    while True:
        rl = [sock] + ([srv] if srv else []) + list(clients)
        r, _, _ = select.select(rl, [], [], 0.05)
        for s in r:
            if s is sock:
                try:
                    data = sock.recv(4096)
                except OSError:
                    return
                if not data:
                    return
                m.feed(data)
            elif s is srv:
                c, _ = srv.accept()
                clients[c] = bytearray()
            else:
                data = s.recv(1024)
                if not data:
                    del clients[s]
                    s.close()
                    continue
                clients[s] += data
                while b"\n" in clients[s]:
                    i = clients[s].index(b"\n")
                    m.control(bytes(clients[s][:i]).decode("ascii", "replace").strip())
                    del clients[s][:i + 1]
        m.tick()


def selftest():
    """時計を手で進めて、動きを確かめる。"""
    clock = [1000.0]
    got = bytearray()
    m = Modem(got.extend, remote="answer")
    m.now = lambda: clock[0]
    fails = []

    def send(cmd):
        got.clear()
        m.feed((cmd + "\r").encode())
        return got.decode()

    def advance(sec):
        clock[0] += sec
        got.clear()
        m.tick()
        return got.decode()

    def check(name, cond):
        print(("ok   " if cond else "FAIL ") + name)
        if not cond:
            fails.append(name)

    send("ATE0")
    check("AT に OK", "OK" in send("AT"))
    check("SIM が READY", "+CPIN: READY" in send("AT+CPIN?"))
    check("在圏", "+CREG: 0,1" in send("AT+CREG?"))
    check("エコーを切れる", send("AT") == "\r\nOK\r\n")
    check("知らない命令は ERROR", "ERROR" in send("AT+NOPE"))

    # 発信 → 呼出し → 相手が出る → 切る
    check("発信は OK", "OK" in send("ATD0312345678;"))
    check("発信中は stat 2", ",2,0,0," in send("AT+CLCC"))
    advance(0.6)
    check("呼出し中は stat 3", ",3,0,0," in send("AT+CLCC"))
    advance(1.6)
    check("相手が出ると stat 0", ",0,0,0," in send("AT+CLCC"))
    check("通話中の発信は拒否", "ERROR" in send("ATD0399999999;"))
    check("切ると OK", "OK" in send("AT+CHUP"))
    check("切ったあとは一覧が空", "+CLCC" not in send("AT+CLCC"))

    # 話中
    m.remote = "busy"
    send("ATD0312345678;")
    advance(0.6)
    check("話中は BUSY", "BUSY" in advance(1.6))
    check("話中のあとは一覧が空", "+CLCC" not in send("AT+CLCC"))

    # 出ない
    m.remote = "noanswer"
    send("ATD0312345678;")
    advance(0.6)
    check("出ないと NO ANSWER", "NO ANSWER" in advance(3.1))

    # 着信
    send("AT+CLIP=1")
    m.incoming("09012345678")
    out = advance(0.1)
    check("RING と +CLIP", "RING" in out and '+CLIP: "09012345678"' in out)
    check("着信中は stat 4", ",1,4,0,0," in send("AT+CLCC"))
    check("ATA で OK", "OK" in send("ATA"))
    check("応答すると stat 0", ",1,0,0,0," in send("AT+CLCC"))
    m.remote_hangup()
    check("相手が切ると NO CARRIER", "NO CARRIER" in (got.decode()))
    m.incoming("09012345678")
    advance(10.1)
    check("応答しないと相手があきらめる", m.call is None)

    # SIM と圏外
    m.sim = "pin"
    check("PIN 待ちで通常の発信は拒否", "SIM PIN required" in send("ATD0312345678;"))
    check("PIN 待ちでも 110 は通る", "OK" in send("ATD110;"))
    check("緊急は emg と記録", m.call and m.call["emg"])
    send("ATH")
    m.reg = False
    check("圏外でも 118 は通る", "OK" in send("ATD118;"))
    send("ATH")
    check("184 付きの 119 も通る", "OK" in send("ATD184119;"))
    send("ATH")
    m.sim = "ready"
    check("圏外で通常の発信は NO CARRIER", "NO CARRIER" in send("ATD0312345678;"))
    m.sim = "none"
    m.reg = True
    check("SIM なしで通常の発信は拒否", "SIM not inserted" in send("ATD0312345678;"))
    check("データ通話（; なし）は拒否", "ERROR" in send("ATD*99#"))
    check("番号に変な文字は拒否", "ERROR" in send("ATDabc;"))

    print("失敗: %d" % len(fails))
    return 1 if fails else 0


def main():
    if len(sys.argv) == 2 and sys.argv[1] == "--selftest":
        return selftest()
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        return 2
    s = connect(sys.argv[1])
    if s is None:
        return 1
    say("connected")
    run(s, sys.argv[2] if len(sys.argv) == 3 else None)
    return 0


if __name__ == "__main__":
    sys.exit(main())
