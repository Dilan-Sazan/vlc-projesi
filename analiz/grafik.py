"""Deney CSV'lerinden rapor sekillerini uretir: analiz/veri/*.csv -> analiz/sekiller/*.png

  python analiz/grafik.py

Her olcum noktasi icin (kosul basina) en son olcum kullanilir; --tekrar ile alinmis ayni zamanli
olcumler ortalanir. Analitik beklentiler rapor Tablo 9'dan alinmistir (hesaplanmis, olculmus degil).
"""

from __future__ import annotations

from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

KOK = Path(__file__).resolve().parent
VERI = KOK / "veri"
SEKIL = KOK / "sekiller"

# Kategorik palet (sabit sira, dataviz basvuru paleti; validate_palette.js ile dogrulandi)
RENK = {"Manchester": "#257de0", "NRZ-OOK": "#f47230", "4-PPM": "#00b894",
        "Stop-and-Wait": "#257de0", "Go-Back-N": "#f47230", "Selective Repeat": "#00b894"}
ISARET = {"Manchester": "o", "NRZ-OOK": "s", "4-PPM": "^"}
METIN, IKINCIL, IZGARA = "#1f1f1f", "#6b6b6b", "#e6e6e6"

# Rapor Tablo 9: hatasiz kanalda hesaplanan net hiz (bit/s), 10 kcip/s, FEC kapali
ANALITIK = {(16, "Stop-and-Wait"): 2319, (16, "Go-Back-N"): 3333, (16, "Selective Repeat"): 3333,
            (64, "Stop-and-Wait"): 3879, (64, "Go-Back-N"): 4444, (64, "Selective Repeat"): 4444}


def stil(ax, baslik: str, xlabel: str, ylabel: str) -> None:
    ax.set_title(baslik, loc="left", fontsize=11, color=METIN, pad=10)
    ax.set_xlabel(xlabel, color=IKINCIL, fontsize=9)
    ax.set_ylabel(ylabel, color=IKINCIL, fontsize=9)
    ax.grid(axis="y", color=IZGARA, linewidth=0.8)
    ax.set_axisbelow(True)
    for k in ("top", "right"):
        ax.spines[k].set_visible(False)
    for k in ("left", "bottom"):
        ax.spines[k].set_color("#bdbdbd")
    ax.tick_params(colors=IKINCIL, labelsize=8)


def oku(ad: str) -> pd.DataFrame:
    yol = VERI / f"{ad}.csv"
    return pd.read_csv(yol) if yol.exists() else pd.DataFrame()


def son_olcum(df: pd.DataFrame, anahtar: list[str]) -> pd.DataFrame:
    """Her kosul icin en son zamanli olcum(ler)in ortalamasi."""
    df = df.copy()
    df["_son"] = df.groupby(anahtar)["zaman"].transform("max")
    df = df[df["zaman"] == df["_son"]]
    return df.groupby(anahtar, as_index=False)[["goodput_bit_s", "PER"] if "PER" in df else ["goodput_bit_s"]].mean()


# ---------------------------------------------------------------------- Sekil: T3/T4
def sekil_hiz() -> Path | None:
    df = oku("hiz")
    if df.empty:
        return None
    df["modulasyon"] = df.get("modulasyon", pd.Series(dtype=str)).fillna("Manchester")
    telafi = df.get("asimetri_telafisi", pd.Series(dtype=float)).fillna(0).astype(int)
    yeni = son_olcum(df[telafi == 1], ["modulasyon", "hiz_cip_s"])
    eski = son_olcum(df[(telafi == 0) & (df["modulasyon"] == "Manchester")], ["hiz_cip_s"])

    fig, (a1, a2) = plt.subplots(1, 2, figsize=(10, 4), dpi=200)
    for ax in (a1, a2):
        if not eski.empty:
            y = eski["goodput_bit_s"] / 1000 if ax is a1 else eski["PER"]
            ax.plot(eski["hiz_cip_s"] / 1000, y, color="#9c9c9c", linewidth=1.5, linestyle="--", marker="o",
                    markersize=5, markerfacecolor="white", label="Manchester, asimetri telafisi yok")
        for mod in ("Manchester", "NRZ-OOK", "4-PPM"):
            d = yeni[yeni["modulasyon"] == mod].sort_values("hiz_cip_s")
            if d.empty:
                continue
            y = d["goodput_bit_s"] / 1000 if ax is a1 else d["PER"]
            ax.plot(d["hiz_cip_s"] / 1000, y, color=RENK[mod], linewidth=2, marker=ISARET[mod], markersize=6,
                    markeredgecolor="white", markeredgewidth=1.2, label=mod)
        if ax is a1:  # dogrudan etiketler: en yuksek net hiz (Manchester ve PPM neredeyse ust uste, tek etiket)
            tepe = {m: yeni[yeni["modulasyon"] == m].nlargest(1, "goodput_bit_s") for m in RENK if m in ISARET}
            if not tepe["NRZ-OOK"].empty:
                t = tepe["NRZ-OOK"].iloc[0]
                ax.annotate(f"NRZ-OOK\n{t.goodput_bit_s / 1000:.1f} kbit/s", (t.hiz_cip_s / 1000,
                            t.goodput_bit_s / 1000), xytext=(6, 4), textcoords="offset points", fontsize=7.5,
                            color=METIN)
            if not tepe["Manchester"].empty and not tepe["4-PPM"].empty:
                m, p = tepe["Manchester"].iloc[0], tepe["4-PPM"].iloc[0]
                ax.annotate(f"Manchester {m.goodput_bit_s / 1000:.1f} kbit/s\n4-PPM {p.goodput_bit_s / 1000:.1f} kbit/s",
                            (m.hiz_cip_s / 1000, m.goodput_bit_s / 1000),
                            xytext=(m.hiz_cip_s / 1000 - 6, m.goodput_bit_s / 1000 + 2.2), textcoords="data",
                            fontsize=7.5, color=METIN, ha="center")
    stil(a1, "(a) Net veri hızı", "Çip / slot hızı (k/s)", "Goodput (kbit/s)")
    stil(a2, "(b) Çerçeve hata oranı", "Çip / slot hızı (k/s)", "PER")
    a2.set_ylim(-0.03, 1.03)
    a1.legend(frameon=False, fontsize=7.5, loc="upper left")
    fig.suptitle("T3/T4 — Hız ve modülasyon (LED fotodiyota temas, oda ışığı, 64 B yük, 300 çerçeve/nokta)",
                 fontsize=10, color=METIN, x=0.01, ha="left")
    fig.tight_layout()
    yol = SEKIL / "t3_t4_hiz_modulasyon.png"
    fig.savefig(yol, facecolor="white")
    plt.close(fig)
    return yol


# ---------------------------------------------------------------------- Sekil: T6/H3
def sekil_arq() -> Path | None:
    df = oku("arq")
    if df.empty:
        return None
    df["modulasyon"] = df.get("modulasyon", pd.Series(dtype=str)).fillna("Manchester")
    df = df[(df["modulasyon"] == "Manchester") & (df["yapay_kayip_yuzde"] == 0) & (df["hiz_cip_s"] == 10000)]
    d = son_olcum(df, ["boyut_B", "protokol"])
    protokoller = ["Stop-and-Wait", "Go-Back-N", "Selective Repeat"]
    boyutlar = sorted(d["boyut_B"].unique())

    fig, ax = plt.subplots(figsize=(7, 4), dpi=200)
    gen = 0.26
    for i, p in enumerate(protokoller):
        for j, b in enumerate(boyutlar):
            r = d[(d["protokol"] == p) & (d["boyut_B"] == b)]
            if r.empty:
                continue
            x = j + (i - 1) * (gen + 0.02)
            v = float(r["goodput_bit_s"].iloc[0])
            ax.bar(x, v, width=gen, color=RENK[p], label=p if j == 0 else None, zorder=2)
            a = ANALITIK.get((int(b), p))
            ax.text(x, max(v, a or 0) + 70, f"{v:.0f}", ha="center", fontsize=7.5, color=METIN)
            if a:
                ax.plot([x - gen / 2, x + gen / 2], [a, a], color=METIN, linewidth=1.5, zorder=3,
                        label="Analitik (Tablo 9)" if (i == 0 and j == 0) else None)
    for j, b in enumerate(boyutlar):
        sw = d[(d["protokol"] == "Stop-and-Wait") & (d["boyut_B"] == b)]["goodput_bit_s"]
        gbn = d[(d["protokol"] == "Go-Back-N") & (d["boyut_B"] == b)]["goodput_bit_s"]
        if len(sw) and len(gbn):
            fark = (float(gbn.iloc[0]) / float(sw.iloc[0]) - 1) * 100
            ax.annotate(f"GBN–SW farkı %{fark:.0f}", (j, 0), xytext=(0, -30), textcoords="offset points",
                        ha="center", fontsize=8, color=IKINCIL)
    ax.set_xticks(range(len(boyutlar)), [f"{b} B yük" for b in boyutlar])
    ax.set_ylim(0, 5400)
    stil(ax, "T6 / H3 — ARQ yöntemlerinin net hızı (10 kçip/s, Manchester, kayıpsız)", "", "Goodput (bit/s)")
    ax.legend(frameon=False, fontsize=7.5, ncol=4, loc="upper left")
    fig.tight_layout()
    yol = SEKIL / "t6_arq_goodput.png"
    fig.savefig(yol, facecolor="white")
    plt.close(fig)
    return yol


def main() -> None:
    SEKIL.mkdir(parents=True, exist_ok=True)
    plt.rcParams["font.family"] = "DejaVu Sans"
    for f in (sekil_hiz, sekil_arq):
        yol = f()
        print(f"{f.__name__}: {yol if yol else 'veri yok'}")


if __name__ == "__main__":
    main()
