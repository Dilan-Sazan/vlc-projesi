"""Sesli nisan yardimcisi: vericinin LED'ini yakip sondurur, alicinin D34 seviyesindeki
FARKA gore bilgisayardan bip sesi calar (fark buyudukce ses tizlesir). Ortam isigindan
etkilenmez, cunku yalniz LED'in katkisini olcer. LED'i yavasca cevirip en tiz sesi bulun.

    python nisan.py --tx COM3 --rx COM4 --sure 180

Kayit: her satirda zaman, yanik/sonuk mV ve fark (--kayit ile dosyaya da yazilir).
Port acilirken kartlar resetlenmesin diye DTR/RTS kapali acilir. Yalniz Windows (winsound).
"""
from __future__ import annotations

import argparse
import time

import serial
import winsound


def ac(port: str) -> serial.Serial:
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    s.dtr = False
    s.rts = False
    s.open()
    return s


def seviye(rx: serial.Serial) -> int:
    rx.reset_input_buffer()
    rx.write(b"/esik\n")
    time.sleep(0.12)
    for satir in rx.read(rx.in_waiting or 1).decode(errors="replace").splitlines():
        if satir.startswith("@ESIK"):          # @ESIK,esik_mV,D34_mV,dijital
            return int(satir.split(",")[2])
    return 0


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tx", default="COM3", help="LED'i yakilacak kart")
    ap.add_argument("--rx", default="COM4", help="olcum yapilacak (alici) kart")
    ap.add_argument("--sure", type=float, default=180, help="saniye")
    ap.add_argument("--kayit", help="olcumlerin yazilacagi dosya")
    args = ap.parse_args()

    tx, rx = ac(args.tx), ac(args.rx)
    time.sleep(0.3)
    rx.read(rx.in_waiting or 1)
    kayit = open(args.kayit, "w", encoding="utf-8") if args.kayit else None
    en_iyi = (0, 0.0)
    t0 = time.time()
    try:
        while time.time() - t0 < args.sure:
            tx.write(b"/isik 1\n"); time.sleep(0.08); yanik = seviye(rx)
            tx.write(b"/isik 0\n"); time.sleep(0.08); sonuk = seviye(rx)
            fark, t = yanik - sonuk, time.time() - t0
            en_iyi = max(en_iyi, (fark, t))
            satir = f"{t:5.1f} s  yanik={yanik} mV  sonuk={sonuk} mV  fark={fark} mV"
            print(satir)
            if kayit:
                kayit.write(satir + "\n"); kayit.flush()
            winsound.Beep(int(200 + max(0, min(fark, 1000)) * 3), 100)   # 0 mV -> 200 Hz, 1000 mV -> 3200 Hz
    finally:
        tx.write(b"/isik 1\n")
        winsound.Beep(1000, 600); winsound.Beep(1500, 600)
        print(f"En iyi fark: {en_iyi[0]} mV ({en_iyi[1]:.1f}. saniye)")


if __name__ == "__main__":
    main()
