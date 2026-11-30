"""Dosya aktarimi: parcalara bolme, birlestirme ve SHA-256 ile uctan uca dogrulama (rapor 7.2).

Her parca bir DATA cercevesinin yukudur (en fazla 64 B). Ilk bayt parca turudur:

  Ust bilgi 'M': [ 'M' | oturum (1) | parca_sayisi (2) | boyut (4) | SHA-256 (32) | ad (<= 24 B, UTF-8) ]
  Veri      'D': [ 'D' | oturum (1) | sira (2) | veri (<= 60 B) ]

Tamsayilar buyuk-endian. `oturum` rastgele bir bayttir: onceki aktarimdan gecikmeli gelen
parcalarin yeni dosyaya karismasini onler. CRC-16 + ARQ cerceve duzeyinde butunlugu saglar;
SHA-256 ise parcalama/birlestirme dahil tum zincirin dogru calistigini uctan uca kanitlar.
"""

from __future__ import annotations

import hashlib
import struct
from dataclasses import dataclass, field

YUK_SINIRI = 64
VERI_BASLIGI = 4  # 'D' + oturum + sira
PARCA_VERISI = YUK_SINIRI - VERI_BASLIGI  # 60 B
UST_BASLIK = struct.Struct(">cBHI32s")  # 40 B
AD_SINIRI = YUK_SINIRI - UST_BASLIK.size  # 24 B


def _ad_kirp(ad: str) -> bytes:
    b = ad.encode("utf-8")[:AD_SINIRI]
    return b.decode("utf-8", errors="ignore").encode("utf-8")  # yarim kalan cok baytli karakteri at


def parcala(veri: bytes, ad: str, oturum: int, parca_verisi: int = PARCA_VERISI) -> list[bytes]:
    """Dosyayi cerceve yuklerine boler; ilk eleman ust bilgi parcasidir."""
    if not 1 <= parca_verisi <= PARCA_VERISI:
        raise ValueError(f"parca verisi 1..{PARCA_VERISI} olmali")
    sayi = -(-len(veri) // parca_verisi)
    if sayi > 0xFFFF:
        raise ValueError(f"dosya cok buyuk: en fazla {0xFFFF * parca_verisi} B")
    ust = UST_BASLIK.pack(b"M", oturum & 0xFF, sayi, len(veri), hashlib.sha256(veri).digest()) + _ad_kirp(ad)
    parcalar = [ust]
    for i in range(sayi):
        parcalar.append(struct.pack(">cBH", b"D", oturum & 0xFF, i) + veri[i * parca_verisi:(i + 1) * parca_verisi])
    return parcalar


@dataclass
class Birlestirici:
    """Gelen yukleri (herhangi bir sirada, tekrarli olabilir) toplayip dosyayi yeniden kurar."""

    oturum: int | None = None  # None: ilk gorulen oturuma kilitlenir
    ad: str = ""
    boyut: int | None = None
    parca_sayisi: int | None = None
    ozet: bytes = b""
    parcalar: dict[int, bytes] = field(default_factory=dict)
    tekrar: int = 0
    yabanci: int = 0  # baska oturumdan ya da bicimi bozuk yukler

    def ekle(self, yuk: bytes) -> None:
        if len(yuk) < VERI_BASLIGI or yuk[:1] not in (b"M", b"D"):
            self.yabanci += 1
            return
        if self.oturum is None:
            self.oturum = yuk[1]
        if yuk[1] != self.oturum:
            self.yabanci += 1
            return
        if yuk[:1] == b"M":
            if len(yuk) < UST_BASLIK.size:
                self.yabanci += 1
                return
            if self.boyut is not None:
                self.tekrar += 1
                return
            _, _, self.parca_sayisi, self.boyut, self.ozet = UST_BASLIK.unpack_from(yuk)
            self.ad = yuk[UST_BASLIK.size:].decode("utf-8", errors="replace")
            return
        sira = struct.unpack_from(">H", yuk, 2)[0]
        if sira in self.parcalar:
            self.tekrar += 1
            return
        self.parcalar[sira] = yuk[VERI_BASLIGI:]

    def eksikler(self) -> list[int]:
        if self.parca_sayisi is None:
            return []
        return [i for i in range(self.parca_sayisi) if i not in self.parcalar]

    @property
    def ust_bilgi_var(self) -> bool:
        return self.boyut is not None

    @property
    def tamam(self) -> bool:
        return self.ust_bilgi_var and not self.eksikler()

    def veri(self) -> bytes:
        if not self.tamam:
            raise ValueError("dosya henuz tamamlanmadi")
        assert self.parca_sayisi is not None
        return b"".join(self.parcalar[i] for i in range(self.parca_sayisi))[: self.boyut]

    def dogrula(self) -> bool:
        """Birlestirilen verinin SHA-256 ozeti gonderenin bildirdigi ozetle ayni mi?"""
        return self.tamam and len(self.veri()) == self.boyut and hashlib.sha256(self.veri()).digest() == self.ozet
