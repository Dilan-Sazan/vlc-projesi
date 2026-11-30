import hashlib
import random
import unittest

from vlc.dosya import AD_SINIRI, PARCA_VERISI, YUK_SINIRI, Birlestirici, parcala


class TestDosya(unittest.TestCase):
    def setUp(self):
        self.rng = random.Random(7)

    def veri(self, n):
        return bytes(self.rng.randrange(256) for _ in range(n))

    def test_yukler_cerceveye_sigar(self):
        for n in (0, 1, 59, 60, 61, 1000):
            parcalar = parcala(self.veri(n), "rapor.pdf", 5)
            self.assertEqual(len(parcalar), 1 + -(-n // PARCA_VERISI))
            self.assertTrue(all(len(p) <= YUK_SINIRI for p in parcalar))

    def test_karisik_sira_ve_tekrar(self):
        veri = self.veri(1234)
        parcalar = parcala(veri, "deneme.bin", 9)
        gelen = parcalar + parcalar[3:10]  # ARQ'nun kacirdigi ACK sonrasi tekrarlar
        self.rng.shuffle(gelen)
        b = Birlestirici()
        for p in gelen:
            b.ekle(p)
        self.assertTrue(b.tamam)
        self.assertTrue(b.dogrula())
        self.assertEqual(b.veri(), veri)
        self.assertEqual(b.ad, "deneme.bin")
        self.assertEqual(b.tekrar, 7)

    def test_eksik_parca(self):
        parcalar = parcala(self.veri(500), "x", 1)
        b = Birlestirici()
        for i, p in enumerate(parcalar):
            if i not in (2, 5):
                b.ekle(p)
        self.assertFalse(b.tamam)
        self.assertEqual(b.eksikler(), [1, 4])  # parca sirasi = liste sirasi - 1 (ilk eleman ust bilgi)
        b.ekle(parcalar[2])
        b.ekle(parcalar[5])
        self.assertTrue(b.dogrula())

    def test_bozuk_veri_sha_ile_yakalanir(self):
        # CRC'den kacan (ya da birlestirmede olusan) bir hata SHA-256 karsilastirmasinda gorulur
        parcalar = parcala(self.veri(300), "x", 1)
        bozuk = bytearray(parcalar[3])
        bozuk[-1] ^= 0x01
        parcalar[3] = bytes(bozuk)
        b = Birlestirici()
        for p in parcalar:
            b.ekle(p)
        self.assertTrue(b.tamam)
        self.assertFalse(b.dogrula())

    def test_baska_oturum_karismaz(self):
        eski = parcala(self.veri(200), "eski", 1)
        yeni_veri = self.veri(200)
        yeni = parcala(yeni_veri, "yeni", 2)
        b = Birlestirici(oturum=2)
        for p in eski[1:] + yeni:
            b.ekle(p)
        self.assertEqual(b.veri(), yeni_veri)
        self.assertEqual(b.yabanci, len(eski) - 1)

    def test_bos_dosya_ve_uzun_turkce_ad(self):
        ad = "çok_uzun_türkçe_dosya_adı_ğüşiöç.txt"
        b = Birlestirici()
        for p in parcala(b"", ad, 3):
            b.ekle(p)
        self.assertTrue(b.dogrula())
        self.assertEqual(b.veri(), b"")
        self.assertLessEqual(len(b.ad.encode()), AD_SINIRI)
        self.assertTrue(ad.startswith(b.ad))
        self.assertEqual(b.ozet, hashlib.sha256(b"").digest())


if __name__ == "__main__":
    unittest.main()
