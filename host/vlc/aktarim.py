"""Dosya aktariminin seri port tarafi: parcalari `/hex` ile karta verir, `@RX` satirlarindan dosyayi kurar.

Gonderen kartta `/log 1` acikken firmware her parca icin `@ACK,sira,deneme,rtt_us` ya da
`@FAIL,sira` yazar. Firmware sira numarasini kuyruktan cikis sirasiyla verdigi icin (ve `/sifirla`
sonrasi 0'dan basladigi icin) i. kabul edilen satir i mod 256 sirasini alir; boylece her onay
hangi parcaya ait oldugu bilinir ve basarisiz parcalar uygulama duzeyinde yeniden kuyruga alinir.
Kartin kuyrugu 16 mesajliktir; ucustaki parca sayisi bunun altinda tutulur (akis denetimi).
"""

from __future__ import annotations

import time
from collections import deque
from dataclasses import dataclass, field
from typing import Callable

from .dosya import Birlestirici
from .dugum import Dugum

KUYRUK = 16


@dataclass
class GonderimSonucu:
    onaylanan: int = 0
    yeniden_gonderim: int = 0  # ARQ katmanindaki tekrarlar (deneme - 1 toplami)
    uygulama_tekrari: int = 0  # @FAIL sonrasi parcanin bastan kuyruga alinmasi
    rtt_us: list[int] = field(default_factory=list)


def hazirla(d: Dugum, protokol: str, pencere: int, mod: str, hiz: int, fec: int) -> None:
    for k in ("/sessiz 1", "/kayip 0", f"/fec {fec}", f"/mod {mod}", f"/hiz {hiz}", f"/arq {protokol}",
              f"/pencere {pencere}", "/sifirla", "/log 1"):
        d.komut(k)
    d.satirlar(0.1)


def birak(d: Dugum) -> None:
    for k in ("/log 0", "/sessiz 0"):
        d.komut(k)


def rx_satiri(satir: str) -> bytes | None:
    """'@RX,sira,uzunluk,ONALTILIK' -> yuk baytlari."""
    if not satir.startswith("@RX,"):
        return None
    parca = satir.split(",")
    if len(parca) != 4:
        return None
    try:
        yuk = bytes.fromhex(parca[3])
    except ValueError:
        return None
    return yuk if len(yuk) == int(parca[2]) else None


def gonder(d: Dugum, parcalar: list[bytes], sec: list[int] | None = None, ucusta: int = 12,
           deneme_siniri: int = 3, yan: Callable[[], bool] | None = None,
           sessizlik_s: float = 15.0, ilerleme: Callable[[int, int], None] | None = None,
           sonuc: GonderimSonucu | None = None, sira_baslangic: int = 0) -> tuple[GonderimSonucu, int]:
    """`parcalar[sec]` yuklerini gonderir; hepsi onaylanana (ya da `yan()` True donene) kadar bekler.

    `yan`: her turda cagrilir (ayni bilgisayardaki alicinin portunu bosaltmak icin); True donerse durur.
    Donus: (sonuc, sonraki firmware sira numarasi).
    """
    if not 1 <= ucusta < KUYRUK:
        raise ValueError(f"ucusta 1..{KUYRUK - 1} olmali")
    sonuc = sonuc or GonderimSonucu()
    bekleyen = deque(range(len(parcalar)) if sec is None else sec)
    toplam = len(bekleyen)
    ucus: dict[int, int] = {}  # firmware sira -> parca indeksi
    basarisiz: dict[int, int] = {}
    sira = sira_baslangic
    bitti = 0
    son_ilerleme = time.time()
    while bekleyen or ucus:
        while bekleyen and len(ucus) < ucusta:
            i = bekleyen.popleft()
            d.komut("/hex " + parcalar[i].hex().upper(), 0)
            ucus[sira] = i
            sira = (sira + 1) % 256
        for s in d.oku():
            if s.startswith("@ACK,"):
                _, sq, deneme, rtt = s.split(",")
                if ucus.pop(int(sq), None) is None:
                    continue
                sonuc.onaylanan += 1
                sonuc.yeniden_gonderim += int(deneme) - 1
                sonuc.rtt_us.append(int(rtt))
                bitti += 1
                son_ilerleme = time.time()
                if ilerleme:
                    ilerleme(bitti, toplam)
            elif s.startswith("@FAIL,"):
                i = ucus.pop(int(s.split(",")[1]), None)
                if i is None:
                    continue
                basarisiz[i] = basarisiz.get(i, 0) + 1
                if basarisiz[i] > deneme_siniri:
                    raise RuntimeError(f"parca {i} {deneme_siniri + 1} kez onaysiz kaldi: isik hizali mi?")
                sonuc.uygulama_tekrari += 1
                bekleyen.append(i)
                son_ilerleme = time.time()
            elif s.startswith("@DOLU") or s.startswith("@HATA"):
                raise RuntimeError(f"{d.ad}: kart parcayi reddetti ({s})")
        if yan and yan():
            break
        if time.time() - son_ilerleme > sessizlik_s:
            raise TimeoutError(f"{d.ad}: {sessizlik_s:.0f} s boyunca onay gelmedi (isik hizali mi?)")
        time.sleep(0.002)
    return sonuc, sira


class Alici:
    """Alan kartin `@RX` satirlarini Birlestirici'ye aktarir."""

    def __init__(self, d: Dugum, oturum: int | None = None):
        self.d = d
        self.b = Birlestirici(oturum=oturum)
        self.ilk_rx: float | None = None
        self.son_rx: float | None = None

    def bosalt(self) -> bool:
        for s in self.d.oku():
            yuk = rx_satiri(s)
            if yuk is None:
                continue
            simdi = time.time()
            self.ilk_rx = self.ilk_rx or simdi
            self.son_rx = simdi
            self.b.ekle(yuk)
        return self.b.tamam
