"""aktarim.gonder / Alici icin donanimsiz test: firmware'in seri davranisini taklit eden sahte kartlar."""

import random
import unittest

from vlc import aktarim
from vlc.dosya import parcala


class SahteKart:
    """Kuyruk (16), sira numarasi (kuyruktan cikis sirasi), @ACK/@FAIL ve karsi kartta @RX uretir."""

    def __init__(self, karsi=None, fail_orani=0.0, kayip_rx=0.0, seed=1):
        self.ad = "sahte"
        self.karsi = karsi
        self.kuyruk = []
        self.cikis = []
        self.sira = 0
        self.rng = random.Random(seed)
        self.fail_orani = fail_orani
        self.kayip_rx = kayip_rx
        self.maks_kuyruk = 0

    def komut(self, metin, bekleme=0):
        assert metin.startswith("/hex ")
        if len(self.kuyruk) >= aktarim.KUYRUK:
            self.cikis.append("@DOLU")
            return
        self.kuyruk.append(bytes.fromhex(metin[5:]))
        self.maks_kuyruk = max(self.maks_kuyruk, len(self.kuyruk))

    def oku(self):
        # Her yoklamada en fazla 3 cerceve "gonderilir" (kuyruk gercekte de birikir)
        for _ in range(min(3, len(self.kuyruk))):
            yuk = self.kuyruk.pop(0)
            sq = self.sira
            self.sira = (self.sira + 1) % 256
            if self.rng.random() < self.fail_orani:
                self.cikis.append(f"@FAIL,{sq}")
                continue
            deneme = 1 + (self.rng.random() < 0.2)
            self.cikis.append(f"@ACK,{sq},{deneme},{40000 + sq}")
            if self.karsi is not None:
                self.karsi.cikis.append("<- gurultu satiri")
                self.karsi.cikis.append(f"@RX,{sq},{len(yuk)},{yuk.hex().upper()}")
        c, self.cikis = self.cikis, []
        return c


class TestAktarim(unittest.TestCase):
    def aktar(self, n, fail_orani=0.0, seed=1):
        veri = bytes(random.Random(seed).randrange(256) for _ in range(n))
        parcalar = parcala(veri, "x.bin", 42)
        alan = SahteKart()
        gonderen = SahteKart(karsi=alan, fail_orani=fail_orani, seed=seed)
        alici = aktarim.Alici(alan, oturum=42)
        sonuc, sira = aktarim.gonder(gonderen, parcalar, yan=alici.bosalt, sessizlik_s=2, deneme_siniri=10)
        alici.bosalt()
        return veri, alici, sonuc, gonderen, sira, parcalar

    def test_kayipsiz(self):
        veri, alici, sonuc, g, sira, parcalar = self.aktar(5000)  # 85 parca + 1 -> sira 256'yi asar
        self.assertTrue(alici.b.dogrula())
        self.assertEqual(alici.b.veri(), veri)
        self.assertEqual(sira, len(parcalar) % 256)
        self.assertLess(g.maks_kuyruk, aktarim.KUYRUK)

    def test_fail_sonrasi_parca_yeniden_kuyruga_alinir(self):
        veri, alici, sonuc, *_ = self.aktar(3000, fail_orani=0.15, seed=3)
        self.assertGreater(sonuc.uygulama_tekrari, 0)
        self.assertTrue(alici.b.dogrula())

    def test_rx_satiri(self):
        self.assertEqual(aktarim.rx_satiri("@RX,5,3,414243"), b"ABC")
        self.assertIsNone(aktarim.rx_satiri("@RX,5,4,414243"))  # uzunluk tutmuyor
        self.assertIsNone(aktarim.rx_satiri("@RX,5,2,4G41"))
        self.assertIsNone(aktarim.rx_satiri("<- ALINDI #5"))


if __name__ == "__main__":
    unittest.main()
