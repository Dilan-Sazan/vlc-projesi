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
2. **Tools > Board > Boards Manager** → "esp32" (Espressif Systems) paketini kurun (3.x sürümü).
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
| LED sürücü | GPIO 25 | 1 kΩ → 2N2222 tabanı; LED + 82–100 Ω, 5 V hattan |
| Alıcı dijital | GPIO 26 | LM358 karşılaştırıcı çıkışı, 3,3k/10k bölücüden |
| Alıcı analog | GPIO 34 | LM358 yükselteç çıkışı (SNR ölçümü; ADC1) |

Karşılaştırıcı çıkışı ışık varken DÜŞÜK oluyorsa `config.h` içinde `RX_INVERTED 1` yapın.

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
- [ ] Verici zamanlayıcı kesmesi / alıcı kenar kesmesi (PHY)
- [ ] Geri kanal ve ARQ (SW / GBN / SR)
- [ ] NRZ-OOK ve 4-PPM
- [ ] Python gönderici/alıcı, test yürütücü, CSV kaydı
- [ ] T1–T7 deneyleri ve analiz
