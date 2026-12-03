# Görünür Işık Haberleşmesi (VLC) ile Uçtan Uca Veri İletimi

BİL321 Veri İletişimi dönem projesi — Dilan SAZAN.
İki ESP32, beyaz LED vericiler ve BPW34 + LM358 alıcı ön uçlarıyla çift yönlü, düşük maliyetli VLC bağlantısı.
Hazır haberleşme kütüphanesi kullanılmadan katmanlı protokol yığını: OOK / Manchester / 4-PPM, CRC-16-CCITT,
Hamming(7,4), Stop-and-Wait / Go-Back-N / Selective Repeat ARQ.

## Klasör yapısı

```
firmware/
  vlc_node/         Ana düğüm yazılımı (Arduino IDE sketch'i)
    vlc_node.ino
    config.h        Pinler ve varsayılan ayarlar
    src/            Protokol çekirdeği: crc16, hamming74, frame, manchester, selftest
  donanim_testi/    1. hafta devre doğrulama sketch'i
host/
  vlc/              Protokolün Python referans uygulaması (firmware ile birebir aynı davranış)
  tests/            Python birim testleri
analiz/             Deney verisi analizi ve grafikler (ileride)
docs/               Rapor ve şekiller
```

## Kurulum

### Arduino IDE + ESP32
1. Arduino IDE → **File > Preferences > Additional boards manager URLs** alanına ekleyin:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. **Tools > Board > Boards Manager** → "esp32" (Espressif Systems) paketini kurun (3.x veya 4.x; 4.0.0 ile derlendi).
3. **Tools > Board** → *ESP32 Dev Module* seçin, kartın COM portunu seçin.
4. **File > Open** → `firmware/vlc_node/vlc_node.ino`. `src/` klasörü otomatik derlenir.
5. Yükleyip Seri Monitörü 115200 baud ile açın; açılışta öz-test sonucu görünür (`Oz-test BASARILI`).

### Python
```
cd host
pip install -r requirements.txt
python -m unittest discover -s tests -t .
```

## Pin bağlantıları (her iki düğümde aynı)

| Sinyal | ESP32 pini | Not |
|---|---|---|
| LED sürücü | GPIO 25 | 1 kΩ → 2N2222 tabanı; LED + 2×220 Ω paralel (≈110 Ω), 5 V hattan |
| Alıcı dijital | GPIO 26 | LM358 karşılaştırıcı çıkışı, 1k üst / 4,7k alt bölücüden |
| Alıcı analog | GPIO 34 | LM358 yükselteç çıkışı (SNR ölçümü; ADC1), 10 kΩ seri dirençle |
| Karşılaştırıcı eşiği | GPIO 35 | Eşik bölücüsünün orta noktası, 10 kΩ seri dirençle (yalnız ölçüm; ADC1) |

Karşılaştırıcı çıkışı ışık varken DÜŞÜK oluyorsa `config.h` içinde `RX_INVERTED 1` yapın.

### Kurulan devre (prototip, 2026-11-28)

- **Alıcı 1. aşama (transempedans):** BPW34 sıfır öngerilimli — katot LM358 pin 2'ye, anot GND'ye; pin 3 GND;
  Rf = 10 kΩ (geçici, 100 kΩ / 1 MΩ ile değiştirilecek). Çıkış (pin 1) → 10 kΩ → GPIO 34.
- **Alıcı 2. aşama (karşılaştırıcı):** pin 5 ← 1. aşama çıkışı; pin 6 ← sabit eşik 10k (3,3 V'tan) / 3,3k (GND'ye)
  ≈ 1,16 V (trimpot yerine). Pin 7 → 1k / 4,7k bölücü → GPIO 26 (LM358 VOH ≈ 3,2 V'u ESP32 VIH 2,48 V'un üstünde tutar).
- **Ölçüm (LED fotodiyota yakın, 10 kΩ Rf):** `f 5000` (10 kçip/s) → 10000 kenar/s, düşük darbe ort. 110 µs
  (86–132), yüksek ort. 89 µs (86–121). ≈ ±10 µs görev oranı bozulması; Manchester eşikleri (150 / 250 µs) için yeterli.

## Deney yürütücüsü (Python)

İki kart aynı bilgisayara bağlıyken (varsayılan A = COM3, B = COM4; Arduino Seri Monitörü kapalı olmalı),
`host` klasöründen:

```
python deney.py hizala                                    # iki yönde ışık seviyesi / Q faktörü
python deney.py ber --adet 1000 --boyut 64 --etiket "mesafe=50cm;isik=oda"   # T1, T2, T7
python deney.py hiz --hizlar 2000,5000,10000,20000,30000,40000              # T3
python deney.py mod --etiket "isik=oda"                                     # T4 (man, ook, ppm)
python deney.py fec --boyutlar 16,64                                         # T5
python deney.py arq --protokoller sw,gbn,sr --boyut 64 --adet 200            # T6
```

`--mod man|ook|ppm` modülasyonu seçer (kartlarda `/mod`), `--yon BA` ters yönü ölçer, `--tekrar N` ölçümü tekrarlar. Sonuçlar `analiz/veri/*.csv` dosyalarına eklenir;
`--etiket` içindeki her `anahtar=değer` ayrı bir sütun olur. BER, yükün PRBS-15 ile doldurulup alıcıda bit bit
karşılaştırılmasıyla ölçülür (CRC'si bozuk çerçeveler dahil); hata yoksa %95 güvenli üst sınır 3/N yazılır.

## Protokol notları

- **Çerçeve:** `AA AA | 7E | tür | sıra | uzunluk | yük (≤64 B) | CRC-16`, MSB önce. CRC tür+sıra+uzunluk+yük üzerinden.
  FEC açıkken önsöz/SFD kodlanmaz, kalan her bayt iki Hamming(7,4) sözcüğü olur (64 B → 990 bit).
- **Manchester:** 1 = yüksek→düşük, 0 = düşük→yüksek. Her çerçevenin sonuna bir "1" durdurma çipi eklenir;
  böylece son veri çipi bir kenarla biter ve alıcı onu ölçebilir. Boşta LED sönüktür.
- **Senkronizasyon:** 0xAA önsözü Manchester'da **2·Tc** uzunluğunda darbeler üretir. Alıcı ardışık 8 tutarlı
  darbenin ortalamasını 2·Tc kabul eder, sonra her uzun darbeyle bu kestirimi yavaşça günceller.
  Darbe < 1,5·Tc → 1 çip, < 2,5·Tc → 2 çip. Çip çiftleri 00/11 ise avda faz kaydırılır, çerçeve içinde ihlal sayılır.

## Durum

- [x] Protokol çekirdeği (CRC, Hamming, çerçeve, Manchester alıcı zinciri) — C++ ve Python, testli
- [x] Donanım test sketch'i
- [x] Verici zamanlayıcı kesmesi / alıcı kenar kesmesi (PHY), karşılaştırıcı asimetrisi telafisi
- [x] Geri kanal ve ARQ (SW / GBN / SR)
- [x] NRZ-OOK ve 4-PPM (firmware; Python referansında yalnız Manchester)
- [x] Test yürütücü ve CSV kaydı (host/deney.py), grafikler (analiz/grafik.py)
- [x] Dosya gönderimi + SHA-256 doğrulama (rapor 7.2): `deney.py dosya <dosya>` (tek PC, `dosya.csv`), `dosya.py gonder|al` (iki PC) — ışıkla doğrulandı: 5,9 kB metin ve 54,5 kB PNG iki yönde SHA-256 eşleşti (~4,1 kbit/s); %20 yapay kayıpla SW/GBN/SR üçünde de eşleşti
- [x] T1 mesafe (B alıcısı Rf = 1 MΩ, loş ortam, fotodiyot önü gölgeli, A LED'i 3×220 Ω paralel): **30 cm'de 10 kçip/s 100/100 çerçeve hatasız** (16 B, 3307 bit/s); 1000 × 64 B'de 771/1000 sağlam, BER 0 (< 7,6·10⁻⁶). 50 cm'de LED katkısı anlık ~300 mV görüldü ama nişan sabit tutulamadı → veri geçmedi (sınırda). Fotodiyot lehimsiz: BPW34 bacaklarının yanına aynı deliğe 3,3k direnç bacağı "kama" olarak itildi.
- [x] Sesli nişan yardımcısı: `python host/nisan.py --tx COM3 --rx COM4` (LED aç/kapa farkına göre bip; ortam ışığından etkilenmez)
- [ ] T2, T5 (mesafede), T7 ve ≥1000 × 3 tekrar ölçümleri
