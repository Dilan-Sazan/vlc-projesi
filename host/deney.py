"""VLC deney yurutucusu: iki ESP32 dugumunu ayni bilgisayardan yonetir, sonuclari CSV'ye yazar.

Ornekler (host klasorunden):
  python deney.py hizala                         # iki yonde isik seviyesi ve Q faktoru
  python deney.py ber --adet 1000 --boyut 64 --etiket mesafe=10cm
  python deney.py hiz --hizlar 2000,5000,10000,20000,30000,40000   (T3)
  python deney.py mod --etiket isik=oda                            (T4: man, ook, ppm)
  python deney.py fec --boyutlar 16,64 --etiket mesafe=10cm        (T5)
  python deney.py arq --protokoller sw,gbn,sr --boyut 64 --adet 200 (T6)
  python deney.py dosya ornek.pdf --protokol sr                    (dosya aktarimi + SHA-256, rapor 7.2)

Ortak secenekler: --a COM3 --b COM4 (A ve B portlari), --yon AB|BA (veriyi gonderen -> alan),
--etiket "anahtar=deger;..." (mesafe, isik, aci gibi olcum kosullari; CSV'ye ayri sutunlar olarak yazilir),
--mod man|ook|ppm (modulasyon; ber, hiz, fec, arq icin).
Sonuclar ../analiz/veri/<deney>.csv dosyalarina eklenir.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import random
import math
import statistics
import sys
import time
from datetime import datetime
from pathlib import Path

from vlc import aktarim
from vlc.dosya import parcala
from vlc.dugum import Dugum

VERI = Path(__file__).resolve().parent.parent / "analiz" / "veri"


# ---------------------------------------------------------------------- yardimcilar
def etiket_ayristir(metin: str) -> dict[str, str]:
    sonuc = {}
    for parca in filter(None, (p.strip() for p in metin.split(";"))):
        anahtar, _, deger = parca.partition("=")
        sonuc[anahtar.strip()] = deger.strip()
    return sonuc


def csv_ekle(ad: str, satir: dict) -> Path:
    VERI.mkdir(parents=True, exist_ok=True)
    yol = VERI / f"{ad}.csv"
    if yol.exists():
        with yol.open(encoding="utf-8", newline="") as f:
            alanlar = next(csv.reader(f), [])
        yeni = [k for k in satir if k not in alanlar]
        if yeni:  # yeni sutun geldiyse dosyayi genisleterek yeniden yaz
            with yol.open(encoding="utf-8", newline="") as f:
                eski = list(csv.DictReader(f))
            alanlar += yeni
            with yol.open("w", encoding="utf-8", newline="") as f:
                w = csv.DictWriter(f, fieldnames=alanlar)
                w.writeheader()
                w.writerows(eski)
    else:
        alanlar = list(satir)
        with yol.open("w", encoding="utf-8", newline="") as f:
            csv.DictWriter(f, fieldnames=alanlar).writeheader()
    with yol.open("a", encoding="utf-8", newline="") as f:
        csv.DictWriter(f, fieldnames=alanlar).writerow(satir)
    return yol


def q_ber(q: float) -> float:
    """Q faktorunden kestirilen BER = Q(q) = 0.5*erfc(q/sqrt(2))."""
    return 0.5 * math.erfc(q / math.sqrt(2))


def ortak(args, deney: str) -> dict:
    return {"zaman": datetime.now().isoformat(timespec="seconds"), "deney": deney, "yon": args.yon,
            **etiket_ayristir(args.etiket)}


def dugumler(args) -> tuple[Dugum, Dugum]:
    a = Dugum(args.a, "A", ayrinti=args.ayrinti).ac()
    b = Dugum(args.b, "B", ayrinti=args.ayrinti).ac()
    return (a, b) if args.yon == "AB" else (b, a)


MOD_ADLARI = {"man": "Manchester", "ook": "NRZ-OOK", "ppm": "4-PPM"}


def hazirla(*ds: Dugum, fec: int = 0, mod: str = "man") -> None:
    for d in ds:
        d.komut("/sessiz 1")
        d.komut("/kayip 0")
        d.komut(f"/fec {fec}")
        d.komut(f"/mod {mod}")
        d.satirlar(0.1)


# ---------------------------------------------------------------------- olcumler
def olc_snr(gonderen: Dugum, alan: Dugum, n: int = 400) -> dict:
    gonderen.isik(True)
    time.sleep(0.2)
    mu1, s1 = alan.adc(n)
    gonderen.isik(False)
    time.sleep(0.2)
    mu0, s0 = alan.adc(n)
    q = (mu1 - mu0) / (s1 + s0) if (s1 + s0) > 0 else float("inf")
    return {"mu1_mV": mu1, "sigma1_mV": s1, "mu0_mV": mu0, "sigma0_mV": s0, "Q": round(q, 2),
            "ber_Q_kestirim": f"{q_ber(q):.3e}" if math.isfinite(q) else "0"}


def olc_ber(gonderen: Dugum, alan: Dugum, adet: int, boyut: int, hiz: int, fec: int, mod: str = "man") -> dict:
    hazirla(gonderen, alan, fec=fec, mod=mod)
    gonderen.komut(f"/hiz {hiz}")
    alan.komut(f"/ber rx {boyut}")
    alan.satirlar(0.1)
    gonderen.komut(f"/ber tx {adet} {boyut}", 0)
    cerceve_bit = (3 + 3 + boyut + 2) * (14 if fec else 8)
    tahmini = adet * (2 * cerceve_bit + 1) / hiz + 5
    m = gonderen.bekle(r"^@BERTX,(\d+),(\d+),(\d+)", tahmini * 2 + 10)
    sure_ms = int(m.group(3))
    time.sleep(0.3)
    alan.satirlar(0.05)
    alan.komut("/ber sonuc", 0)
    r = alan.bekle(r"^@BER,(\d+),(\d+),(\d+),(\d+),(\d+),(\d+),(\d+)", 5)
    ok, bozuk, uzunluk, baslik, bit, hata, duzeltme = map(int, r.groups())
    alinan = ok + bozuk
    kayip = max(0, adet - alinan)
    ber = hata / bit if bit else float("nan")
    return {
        "modulasyon": MOD_ADLARI[mod], "hiz_cip_s": hiz, "fec": fec, "boyut_B": boyut, "gonderilen": adet,
        "saglam": ok, "crc_hatali": bozuk, "uzunluk_hatali": uzunluk, "baslik_hatali": baslik, "kayip": kayip,
        "PER": round((adet - ok) / adet, 5),
        "karsilastirilan_bit": bit, "bit_hatasi": hata, "fec_duzeltme": duzeltme,
        "BER": f"{ber:.3e}",
        "BER_ust_sinir_95": f"{3 / bit:.3e}" if bit and hata == 0 else "",
        "sure_ms": sure_ms,
        "goodput_bit_s": round(ok * boyut * 8 * 1000 / sure_ms) if sure_ms else 0,
    }


def olc_arq(gonderen: Dugum, alan: Dugum, protokol: str, adet: int, boyut: int, pencere: int, kayip: int,
            fec: int, hiz: int, mod: str = "man") -> tuple[dict, list[int]]:
    hazirla(gonderen, alan, fec=fec, mod=mod)
    for d in (gonderen, alan):
        d.komut(f"/arq {protokol}")
    gonderen.komut(f"/pencere {pencere}")
    gonderen.komut(f"/hiz {hiz}")
    gonderen.komut("/log 1")
    alan.komut(f"/kayip {kayip}")
    gonderen.satirlar(0.1)
    alan.satirlar(0.1)
    gonderen.komut(f"/test {adet} {boyut}", 0)
    ara: list[str] = []
    cerceve_s = (2 * (3 + 3 + boyut + 2) * (14 if fec else 8) + 1) / hiz
    m = gonderen.bekle(r"^@TEST,(.*)$", adet * cerceve_s * 12 + 30, topla=ara)
    gonderen.komut("/log 0")
    alan.komut("/kayip 0")
    alanlar = m.group(1).split(",")
    (protokol_adi, pen, uzunluk, hz, fc, kp, sayi, onay, basarisiz, tekrar, ms, goodput, modulasyon) = alanlar
    rtt = [int(s.split(",")[3]) for s in ara if s.startswith("@ACK,")]
    rtt_ms = sorted(x / 1000 for x in rtt)

    def dilim(p: float) -> float:
        return rtt_ms[min(len(rtt_ms) - 1, int(round(p * (len(rtt_ms) - 1))))] if rtt_ms else float("nan")

    ozet = {
        "protokol": protokol_adi, "modulasyon": modulasyon, "pencere": int(pen), "boyut_B": int(uzunluk), "hiz_cip_s": int(hz), "fec": int(fc),
        "yapay_kayip_yuzde": int(kp), "gonderilen": int(sayi), "onaylanan": int(onay), "basarisiz": int(basarisiz),
        "yeniden_gonderim": int(tekrar), "sure_ms": int(ms), "goodput_bit_s": int(goodput),
        "rtt_ort_ms": round(statistics.fmean(rtt_ms), 2) if rtt_ms else "",
        "rtt_medyan_ms": round(statistics.median(rtt_ms), 2) if rtt_ms else "",
        "rtt_p95_ms": round(dilim(0.95), 2) if rtt_ms else "",
    }
    return ozet, rtt


# ---------------------------------------------------------------------- alt komutlar
def k_hizala(args) -> None:
    a = Dugum(args.a, "A", ayrinti=args.ayrinti).ac()
    b = Dugum(args.b, "B", ayrinti=args.ayrinti).ac()
    try:
        for gonderen, alan, yon in ((a, b, "A -> B"), (b, a, "B -> A")):
            s = olc_snr(gonderen, alan)
            durum = "iyi" if s["mu1_mV"] > 2000 else ("zayif" if s["mu1_mV"] > 600 else "ISIK ULASMIYOR")
            doygun = " (ADC doygun: Q anlamsiz, isik ADC olcum sinirini asiyor)" if s["mu1_mV"] >= 3100 else ""
            print(f"{yon}: LED yanik {s['mu1_mV']:.0f} mV, sonuk {s['mu0_mV']:.0f} mV, Q = {s['Q']} -> {durum}{doygun}")
            if args.kaydet:
                csv_ekle("snr", {**ortak(args, "snr"), "yon": yon.replace(" -> ", ""), **s})
    finally:
        a.kapat()
        b.kapat()


def k_ber(args) -> None:
    g, al = dugumler(args)
    try:
        for i in range(args.tekrar):
            s = olc_ber(g, al, args.adet, args.boyut, args.hiz, args.fec, args.mod)
            yol = csv_ekle("ber", {**ortak(args, "ber"), "tekrar": i + 1, **s})
            print(f"[{i + 1}/{args.tekrar}] {s['hiz_cip_s']} cip/s, {s['boyut_B']} B, FEC {s['fec']}: "
                  f"saglam {s['saglam']}/{s['gonderilen']}, PER {s['PER']}, BER {s['BER']}"
                  f"{' (< ' + s['BER_ust_sinir_95'] + ')' if s['BER_ust_sinir_95'] else ''}, "
                  f"goodput {s['goodput_bit_s']} bit/s")
        print(f"-> {yol}")
    finally:
        g.kapat()
        al.kapat()


def k_hiz(args) -> None:
    g, al = dugumler(args)
    try:
        for hiz in [int(x) for x in args.hizlar.split(",")]:
            for i in range(args.tekrar):
                s = olc_ber(g, al, args.adet, args.boyut, hiz, args.fec, args.mod)
                yol = csv_ekle("hiz", {**ortak(args, "hiz"), "tekrar": i + 1, **s})
                print(f"{hiz:>6} cip/s [{i + 1}]: saglam {s['saglam']}/{s['gonderilen']}, PER {s['PER']}, "
                      f"BER {s['BER']}, goodput {s['goodput_bit_s']} bit/s")
        g.komut("/hiz 10000")
        for d in (g, al):
            d.komut("/mod man")
        print(f"-> {yol}")
    finally:
        g.kapat()
        al.kapat()


def k_mod(args) -> None:
    g, al = dugumler(args)
    try:
        for mod in args.modlar.split(","):
            for i in range(args.tekrar):
                s = olc_ber(g, al, args.adet, args.boyut, args.hiz, args.fec, mod)
                yol = csv_ekle("mod", {**ortak(args, "mod"), "tekrar": i + 1, **s})
                print(f"{s['modulasyon']:<10} [{i + 1}]: saglam {s['saglam']}/{s['gonderilen']}, PER {s['PER']}, "
                      f"BER {s['BER']}, goodput {s['goodput_bit_s']} bit/s")
        for d in (g, al):
            d.komut("/mod man")
        print(f"-> {yol}")
    finally:
        g.kapat()
        al.kapat()


def k_fec(args) -> None:
    g, al = dugumler(args)
    try:
        for boyut in [int(x) for x in args.boyutlar.split(",")]:
            for fec in (0, 1):
                for i in range(args.tekrar):
                    s = olc_ber(g, al, args.adet, boyut, args.hiz, fec, args.mod)
                    yol = csv_ekle("fec", {**ortak(args, "fec"), "tekrar": i + 1, **s})
                    print(f"{boyut:>2} B, FEC {fec} [{i + 1}]: saglam {s['saglam']}/{s['gonderilen']}, "
                          f"PER {s['PER']}, BER {s['BER']}, duzeltme {s['fec_duzeltme']}, "
                          f"goodput {s['goodput_bit_s']} bit/s")
        for d in (g, al):
            d.komut("/fec 0")
            d.komut("/mod man")
        print(f"-> {yol}")
    finally:
        g.kapat()
        al.kapat()


def k_arq(args) -> None:
    g, al = dugumler(args)
    try:
        for protokol in args.protokoller.split(","):
            for i in range(args.tekrar):
                ozet, rtt = olc_arq(g, al, protokol, args.adet, args.boyut, args.pencere, args.kayip, args.fec,
                                    args.hiz, args.mod)
                satir = {**ortak(args, "arq"), "tekrar": i + 1, **ozet}
                yol = csv_ekle("arq", satir)
                for sira, us in enumerate(rtt):
                    csv_ekle("arq_rtt", {"zaman": satir["zaman"], "protokol": ozet["protokol"], "tekrar": i + 1,
                                         "boyut_B": ozet["boyut_B"], "yapay_kayip_yuzde": ozet["yapay_kayip_yuzde"],
                                         **etiket_ayristir(args.etiket), "sira": sira, "rtt_us": us})
                print(f"{ozet['protokol']:<17} [{i + 1}]: {ozet['onaylanan']}/{ozet['gonderilen']} onay, "
                      f"{ozet['yeniden_gonderim']} tekrar, goodput {ozet['goodput_bit_s']} bit/s, "
                      f"RTT ort {ozet['rtt_ort_ms']} / medyan {ozet['rtt_medyan_ms']} / %95 {ozet['rtt_p95_ms']} ms")
        for d in (g, al):
            d.komut("/arq sw")
            d.komut("/mod man")
            d.komut("/sessiz 0")
        print(f"-> {yol}")
    finally:
        g.kapat()
        al.kapat()


def k_dosya(args) -> None:
    kaynak = Path(args.dosya)
    veri = kaynak.read_bytes()
    oturum = random.randrange(256)
    parcalar = parcala(veri, kaynak.name, oturum)
    ozet = hashlib.sha256(veri).hexdigest()
    print(f"{kaynak.name}: {len(veri)} B, {len(parcalar) - 1} veri parcasi + 1 ust bilgi, SHA-256 {ozet[:16]}...")
    g, al = dugumler(args)
    try:
        for d in (g, al):
            aktarim.hazirla(d, args.protokol, args.pencere, args.mod, args.hiz, args.fec)
        al.komut(f"/kayip {args.kayip}")
        alici = aktarim.Alici(al, oturum)

        def ilerleme(n, toplam):
            if n % 10 == 0 or n == toplam:
                print(f"\r  {n}/{toplam} parca onaylandi", end="", flush=True)

        t0 = time.time()
        sonuc, sira = aktarim.gonder(g, parcalar, yan=alici.bosalt, ilerleme=ilerleme)
        print()
        turlar = 1
        # Tum parcalar onaylandiysa alici da hepsini teslim etmistir; yine de eksik varsa yeniden iste
        son = time.time() + 5
        while not alici.bosalt() and time.time() < son:
            time.sleep(0.01)
        while not alici.b.tamam and turlar <= 3:
            eksik = [0] if not alici.b.ust_bilgi_var else [i + 1 for i in alici.b.eksikler()]
            print(f"  alicida {len(eksik)} parca eksik, yeniden gonderiliyor")
            sonuc, sira = aktarim.gonder(g, parcalar, sec=eksik, yan=alici.bosalt, sonuc=sonuc, sira_baslangic=sira)
            son = time.time() + 5
            while not alici.bosalt() and time.time() < son:
                time.sleep(0.01)
            turlar += 1
        sure = (alici.son_rx or time.time()) - t0
        b = alici.b
        dogru = b.dogrula()
        if b.tamam:
            cikti = Path(args.cikti)
            cikti.mkdir(parents=True, exist_ok=True)
            hedef = cikti / (b.ad or "alinan.bin")
            hedef.write_bytes(b.veri())
        rtt_ms = sorted(x / 1000 for x in sonuc.rtt_us)
        satir = {**ortak(args, "dosya"), "dosya": kaynak.name, "boyut_B": len(veri), "parca": len(parcalar),
                 "protokol": args.protokol, "pencere": args.pencere, "modulasyon": MOD_ADLARI[args.mod],
                 "hiz_cip_s": args.hiz, "fec": args.fec, "yapay_kayip_yuzde": args.kayip, "sure_s": round(sure, 3),
                 "goodput_bit_s": round(len(veri) * 8 / sure) if sure > 0 else 0,
                 "yeniden_gonderim": sonuc.yeniden_gonderim, "uygulama_tekrari": sonuc.uygulama_tekrari,
                 "tur": turlar, "alicida_tekrar": b.tekrar,
                 "rtt_medyan_ms": round(statistics.median(rtt_ms), 2) if rtt_ms else "",
                 "sha256_gonderen": ozet, "sha256_alan": hashlib.sha256(b.veri()).hexdigest() if b.tamam else "",
                 "sha256_eslesme": int(dogru)}
        yol = csv_ekle("dosya", satir)
        if dogru:
            print(f"SHA-256 ESLESTI: {ozet}\n  {len(veri)} B {sure:.2f} s'de aktarildi, goodput "
                  f"{satir['goodput_bit_s']} bit/s, {sonuc.yeniden_gonderim} ARQ tekrari -> {hedef}")
        elif b.tamam:
            print(f"HATA: SHA-256 ESLESMEDI (gonderen {ozet}, alan {satir['sha256_alan']})")
        else:
            print(f"HATA: dosya tamamlanamadi, {len(b.eksikler())} parca eksik")
        print(f"-> {yol}")
    finally:
        al.komut("/kayip 0")
        for d in (g, al):
            aktarim.birak(d)
        g.kapat()
        al.kapat()


def main(argv: list[str] | None = None) -> int:
    ortak_ap = argparse.ArgumentParser(add_help=False)
    ortak_ap.add_argument("--a", default="COM3", help="A dugumunun portu (varsayilan COM3)")
    ortak_ap.add_argument("--b", default="COM4", help="B dugumunun portu (varsayilan COM4)")
    ortak_ap.add_argument("--yon", choices=["AB", "BA"], default="AB", help="veriyi gonderen -> alan")
    ortak_ap.add_argument("--etiket", default="", help='olcum kosullari, ornek: "mesafe=50cm;isik=oda;aci=0"')
    ortak_ap.add_argument("--ayrinti", action="store_true", help="kartlardan gelen tum satirlari goster")
    ortak_ap.add_argument("--mod", choices=["man", "ook", "ppm"], default="man", help="modulasyon")
    ap = argparse.ArgumentParser(description="VLC deney yurutucusu (BIL321)")
    alt = ap.add_subparsers(dest="komut", required=True)

    p = alt.add_parser("hizala", parents=[ortak_ap], help="iki yonde isik seviyesi, Q faktoru")
    p.add_argument("--kaydet", action="store_true", help="sonucu snr.csv'ye yaz")
    p.set_defaults(f=k_hizala)

    def ber_ortak(p, adet=1000, boyut=64):
        p.add_argument("--adet", type=int, default=adet)
        p.add_argument("--boyut", type=int, default=boyut)
        p.add_argument("--hiz", type=int, default=10000)
        p.add_argument("--fec", type=int, choices=[0, 1], default=0)
        p.add_argument("--tekrar", type=int, default=1)

    p = alt.add_parser("mod", parents=[ortak_ap], help="T4: modulasyon karsilastirmasi")
    ber_ortak(p)
    p.add_argument("--modlar", default="man,ook,ppm")
    p.set_defaults(f=k_mod)

    p = alt.add_parser("ber", parents=[ortak_ap], help="PRBS-15 ile BER/PER olcumu (T1, T2, T7 icin --etiket ile)")
    ber_ortak(p)
    p.set_defaults(f=k_ber)

    p = alt.add_parser("hiz", parents=[ortak_ap], help="T3: cip hizi taramasi")
    ber_ortak(p, adet=500)
    p.add_argument("--hizlar", default="2000,5000,10000,20000,30000,40000")
    p.set_defaults(f=k_hiz)

    p = alt.add_parser("fec", parents=[ortak_ap], help="T5: FEC kapali/acik, yuk boyutlari")
    ber_ortak(p)
    p.add_argument("--boyutlar", default="16,64")
    p.set_defaults(f=k_fec)

    p = alt.add_parser("arq", parents=[ortak_ap], help="T6: SW/GBN/SR karsilastirmasi, gecikme dagilimi")
    p.add_argument("--protokoller", default="sw,gbn,sr")
    p.add_argument("--adet", type=int, default=200)
    p.add_argument("--boyut", type=int, default=64)
    p.add_argument("--pencere", type=int, default=4)
    p.add_argument("--kayip", type=int, default=0, help="alicida yapay kayip yuzdesi")
    p.add_argument("--hiz", type=int, default=10000)
    p.add_argument("--fec", type=int, choices=[0, 1], default=0)
    p.add_argument("--tekrar", type=int, default=1)
    p.set_defaults(f=k_arq)

    p = alt.add_parser("dosya", parents=[ortak_ap], help="dosya aktarimi + SHA-256 dogrulama (rapor 7.2)")
    p.add_argument("dosya", help="gonderilecek dosya")
    p.add_argument("--protokol", choices=["sw", "gbn", "sr"], default="sr")
    p.add_argument("--pencere", type=int, default=4)
    p.add_argument("--hiz", type=int, default=10000)
    p.add_argument("--fec", type=int, choices=[0, 1], default=0)
    p.add_argument("--cikti", default="alinan", help="alinan dosyanin yazilacagi klasor")
    p.add_argument("--kayip", type=int, default=0, help="alicida yapay kayip yuzdesi (ARQ'yu sinamak icin)")
    p.set_defaults(f=k_dosya)

    args = ap.parse_args(argv)
    try:
        args.f(args)
    except TimeoutError as e:
        print(f"HATA: {e}\nKartlar bagli mi, isik hizali mi? 'python deney.py hizala' ile kontrol edin.")
        return 1
    except Exception as e:  # serial.SerialException vb.
        if "PermissionError" in repr(e) or "Erisim" in repr(e) or "Access" in repr(e):
            print("HATA: port kullanimda. Arduino IDE'nin Seri Monitorunu kapatin.")
            return 1
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main())
