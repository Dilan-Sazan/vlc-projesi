"""Isikla dosya gonderme / alma (iki bilgisayarli sunum icin; tek bilgisayarda `deney.py dosya` kullanin).

  Alan bilgisayar  : python dosya.py al COM4 --cikti alinan
  Gonderen bilgisayar: python dosya.py gonder COM3 rapor.pdf

Iki tarafta da ayni --protokol, --mod (ve --fec) secilmeli. Alici, dosya tamamlaninca SHA-256
ozetini gonderenin ust bilgi parcasinda bildirdigi ozetle karsilastirir.
"""

from __future__ import annotations

import argparse
import hashlib
import random
import sys
import time
from pathlib import Path

from vlc import aktarim
from vlc.dosya import parcala
from vlc.dugum import Dugum


def k_gonder(args) -> int:
    kaynak = Path(args.dosya)
    veri = kaynak.read_bytes()
    parcalar = parcala(veri, kaynak.name, random.randrange(256))
    print(f"{kaynak.name}: {len(veri)} B, {len(parcalar)} parca, SHA-256 {hashlib.sha256(veri).hexdigest()}")
    with Dugum(args.port, "gonderen") as d:
        aktarim.hazirla(d, args.protokol, args.pencere, args.mod, args.hiz, args.fec)
        t0 = time.time()
        try:
            sonuc, _ = aktarim.gonder(
                d, parcalar, sessizlik_s=args.sessizlik,
                ilerleme=lambda n, t: print(f"\r  {n}/{t} parca onaylandi", end="", flush=True))
        finally:
            aktarim.birak(d)
        sure = time.time() - t0
    print(f"\nGonderildi: {sure:.2f} s, {round(len(veri) * 8 / sure)} bit/s, "
          f"{sonuc.yeniden_gonderim} ARQ tekrari, {sonuc.uygulama_tekrari} parca yeniden kuyruga alindi")
    return 0


def k_al(args) -> int:
    with Dugum(args.port, "alan") as d:
        aktarim.hazirla(d, args.protokol, args.pencere, args.mod, args.hiz, args.fec)
        alici = aktarim.Alici(d)
        print("Dosya bekleniyor (Ctrl+C ile cikis)...")
        bildirilen = -1
        try:
            while not alici.bosalt():
                b = alici.b
                if b.ust_bilgi_var and len(b.parcalar) // 10 != bildirilen:
                    bildirilen = len(b.parcalar) // 10
                    print(f"\r  {b.ad}: {len(b.parcalar)}/{b.parca_sayisi} parca", end="", flush=True)
                time.sleep(0.01)
        finally:
            aktarim.birak(d)
    b = alici.b
    cikti = Path(args.cikti)
    cikti.mkdir(parents=True, exist_ok=True)
    hedef = cikti / (Path(b.ad).name or "alinan.bin")
    hedef.write_bytes(b.veri())
    ozet = hashlib.sha256(b.veri()).hexdigest()
    sure = (alici.son_rx or 0) - (alici.ilk_rx or 0)
    print(f"\n{hedef}: {b.boyut} B, {sure:.2f} s")
    if b.dogrula():
        print(f"SHA-256 ESLESTI: {ozet}")
        return 0
    print(f"HATA: SHA-256 ESLESMEDI\n  bildirilen {b.ozet.hex()}\n  hesaplanan {ozet}")
    return 2


def main(argv: list[str] | None = None) -> int:
    ortak = argparse.ArgumentParser(add_help=False)
    ortak.add_argument("--protokol", choices=["sw", "gbn", "sr"], default="sr")
    ortak.add_argument("--pencere", type=int, default=4)
    ortak.add_argument("--mod", choices=["man", "ook", "ppm"], default="man")
    ortak.add_argument("--hiz", type=int, default=10000)
    ortak.add_argument("--fec", type=int, choices=[0, 1], default=0)
    ap = argparse.ArgumentParser(description="Isikla dosya aktarimi (BIL321 VLC)")
    alt = ap.add_subparsers(dest="komut", required=True)
    p = alt.add_parser("gonder", parents=[ortak])
    p.add_argument("port")
    p.add_argument("dosya")
    p.add_argument("--sessizlik", type=float, default=15.0, help="bu kadar saniye onay gelmezse vazgec")
    p.set_defaults(f=k_gonder)
    p = alt.add_parser("al", parents=[ortak])
    p.add_argument("port")
    p.add_argument("--cikti", default="alinan")
    p.set_defaults(f=k_al)
    args = ap.parse_args(argv)
    try:
        return args.f(args)
    except KeyboardInterrupt:
        print("\nDurduruldu")
        return 130
    except (TimeoutError, RuntimeError) as e:
        print(f"\nHATA: {e}")
        return 1


if __name__ == "__main__":
    sys.exit(main())
