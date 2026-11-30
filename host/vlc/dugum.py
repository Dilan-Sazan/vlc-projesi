"""Seri port uzerinden bir VLC dugumunu (ESP32, firmware/vlc_node) yonetir.

Firmware '@' ile baslayan satirlari makine okunur sonuc olarak yazar (bkz. vlc_node.ino basi).
Port acilinca kart genellikle yeniden baslar; `ac()` acilis mesajini bekler.
"""

from __future__ import annotations

import re
import time

import serial


class Dugum:
    def __init__(self, port: str, ad: str, baud: int = 115200, ayrinti: bool = False):
        self.port = port
        self.ad = ad
        self.baud = baud
        self.ayrinti = ayrinti
        self.ser: serial.Serial | None = None
        self._kalan = ""

    # ------------------------------------------------------------------ baglanti
    def ac(self, acilis_bekle: float = 5.0) -> "Dugum":
        self.ser = serial.Serial(self.port, self.baud, timeout=0.05)
        self.ser.dtr = False
        self.ser.rts = False
        # Kart yeniden basladiysa "Hazir" satirini bekle; baslamadiysa sure dolunca devam et
        try:
            self.bekle(r"^Hazir", acilis_bekle)
        except TimeoutError:
            pass
        self.satirlar(0.2)
        return self

    def kapat(self) -> None:
        if self.ser:
            self.ser.close()
            self.ser = None

    def __enter__(self) -> "Dugum":
        return self.ac()

    def __exit__(self, *_exc) -> None:
        self.kapat()

    # ------------------------------------------------------------------ okuma / yazma
    def _oku(self) -> list[str]:
        assert self.ser is not None
        veri = self.ser.read(65536)
        if not veri:
            return []
        self._kalan += veri.decode("utf-8", errors="replace")
        *tam, self._kalan = self._kalan.split("\n")
        satirlar = [s.rstrip("\r") for s in tam]
        if self.ayrinti:
            for s in satirlar:
                print(f"[{self.ad}] {s}")
        return satirlar

    def oku(self) -> list[str]:
        """Beklemeden, o ana kadar gelmis tam satirlari dondurur (dongu icinde yoklama icin)."""
        assert self.ser is not None
        if not self.ser.in_waiting:
            return []
        return self._oku()

    def komut(self, metin: str, bekleme: float = 0.15) -> None:
        assert self.ser is not None
        self.ser.write((metin + "\n").encode("utf-8"))
        self.ser.flush()
        if bekleme:
            time.sleep(bekleme)

    def satirlar(self, sure: float) -> list[str]:
        """`sure` saniye boyunca gelen tum satirlari dondurur."""
        son = time.time() + sure
        hepsi: list[str] = []
        while time.time() < son:
            hepsi += self._oku()
        return hepsi

    def bekle(self, desen: str, sure: float, topla: list[str] | None = None) -> re.Match:
        """Desene uyan ilk satiri bekler; aradaki satirlar `topla` listesine eklenir."""
        rx = re.compile(desen)
        son = time.time() + sure
        while time.time() < son:
            for s in self._oku():
                m = rx.search(s)
                if m:
                    return m
                if topla is not None:
                    topla.append(s)
        raise TimeoutError(f"{self.ad}: '{desen}' {sure:.0f} s icinde gelmedi")

    # ------------------------------------------------------------------ olcum komutlari
    def adc(self, n: int = 400) -> tuple[float, float]:
        """Yukseltec cikisinin ortalama ve standart sapmasi (mV)."""
        self.satirlar(0.05)
        self.komut(f"/adc {n}", 0)
        m = self.bekle(r"^@ADC,(\d+),([\d.]+),([\d.]+)", 5)
        return float(m.group(2)), float(m.group(3))

    def isik(self, acik: bool) -> None:
        self.komut(f"/isik {1 if acik else 0}")
