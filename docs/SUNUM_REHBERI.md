# Sunum Rehberi — VLC ile Uçtan Uca Veri İletimi

Bu dosya sunuma hazırlanman için: **ne anlatacağın, nasıl anlatacağın, demoyu nasıl yapacağın ve
hocanın sorabileceği sorular.** Toplam süre **10 dakika**: ~6,5 dk slayt + ~3 dk demo + ~30 sn pay.

**Slaytlar hazır** (10 slayt, her slaytın altında "konuşmacı notu" olarak ne söyleyeceğin yazılı):
https://claude.ai/artifact/S8SietPN2EJrFkYAAfmNJx — PowerPoint (.pptx) veya PDF olarak indirilebilir.

| # | Slayt | Süre | Toplam |
|---|---|---|---|
| 1 | Kapak | 15 sn | 0:15 |
| 2 | Neden ışık? | 30 sn | 0:45 |
| 3 | Temel fikir: LED yanık = 1, sönük = 0 | 35 sn | 1:20 |
| 4 | Sözlük (başvuru; hızlı geç) | 20 sn | 1:40 |
| 5 | Sistem (donanım) | 45 sn | 2:25 |
| 6 | Manchester kodlama | 40 sn | 3:05 |
| 7 | Çerçeve (paket) yapısı | 35 sn | 3:40 |
| 8 | Protokol katmanları (özet) | 25 sn | 4:05 |
| 9 | ARQ nedir? | 40 sn | 4:45 |
| 10 | Sorunlar ve çözümler | 40 sn | 5:25 |
| 11 | Hız ve modülasyon | 30 sn | 5:55 |
| 12 | ARQ karşılaştırması | 30 sn | 6:25 |
| 13 | Dosya ve mesafe | 30 sn | 6:55 |
| 14 | **Canlı demo** | 2 dk 30 sn | 9:25 |
| 15 | Sonuç + sorular | 25 sn | 9:50 |

> Slaytlardaki konuşmacı notları biraz uzun yazıldı; okurken her slaytta 1–2 cümleyi atlayarak bu sürelere sığarsın. Sözlük slaytını okuma, "bu kelimeler sunumda geçecek" deyip geç.

Aşağıdaki 2. bölüm slaytların daha ayrıntılı açıklaması; sunumda hepsini söylemen gerekmiyor,
**konuşmacı notları** 10 dakikaya göre kısaltılmış hâlidir. Süre sıkışırsa 4. ve 6. slaytı kısa geç.

---

## 1. Tek cümlede proje (ezberle)

> "İki ESP32 kartı arasında, hazır hiçbir haberleşme kütüphanesi kullanmadan, **LED ışığıyla**
> çift yönlü veri ilettim; fiziksel katmandan (Manchester kodlama) hata denetimine (CRC, Hamming)
> ve güvenilir iletime (ARQ) kadar bütün katmanları kendim yazdım ve her birini ölçtüm."

Sunumun her yerinde bu cümleye geri dön: **katmanlar + kendim yazdım + ölçtüm.**

---

## 2. Sunum akışı (slayt slayt)

### Slayt 1 — Başlık (15 sn)
Ad, ders (BİL321), proje adı. "Bugün ışıkla veri göndermeyi ve bunu canlı olarak göstereceğim."

### Slayt 2 — Problem ve motivasyon ★ (40 sn)
- VLC (Görünür Işık Haberleşmesi): LED'i insan gözünün fark edemeyeceği hızda yakıp söndürerek veri taşımak.
- Neden? Radyo spektrumu kalabalık; ışık lisans gerektirmez, duvardan geçmez (güvenlik), hastane/uçak gibi
  radyonun istenmediği yerlerde kullanılabilir. Li-Fi bu fikrin ticari adı.
- **Hedef:** düşük maliyetli (iki ESP32 + birkaç lira parça) bir VLC bağlantısını sıfırdan kurmak ve
  katman katman ölçmek.

### Slayt 3 — Sistem blok şeması ★ (60 sn)
```
 PC ──USB── ESP32 A ── LED ~~~~ ışık ~~~~> fotodiyot ── LM358 ── ESP32 B ──USB── PC
                     fotodiyot <~~~~ ışık ~~~~ LED  (geri kanal: onaylar)
```
- **Verici:** ESP32 pini → 2N2222 transistör → LED. (Pin LED'i doğrudan süremez; transistör anahtar görevi görür.)
- **Alıcı 1. aşama — transempedans yükselteç:** fotodiyot ışıkla orantılı çok küçük bir **akım** üretir;
  LM358 bu akımı **gerilime** çevirir. Kazancı geri besleme direnci (Rf) belirler: 10 kΩ → 1 MΩ.
- **Alıcı 2. aşama — karşılaştırıcı:** gerilim eşikten büyükse 1, küçükse 0. ESP32 bu dijital kenarları kesmeyle yakalar.
- Çift yön: her kartta hem verici hem alıcı var → onay (ACK) mesajları geri gelebiliyor.

### Slayt 4 — Protokol yığını (katmanlar) ★ (50 sn)
| Katman | Ne yaptım | Bir cümlelik açıklama |
|---|---|---|
| Fiziksel | Manchester, NRZ-OOK, 4-PPM | Bitleri ışık darbelerine çevirme |
| Senkronizasyon | Önsöz (0xAA) + darbe ölçümü | Alıcı vericinin hızını kendisi öğreniyor |
| Çerçeve | `AA AA │ 7E │ tür │ sıra │ uzunluk │ yük │ CRC` | Veriyi paketlere bölme |
| Hata sezme | CRC-16-CCITT | Bozuk çerçeveyi anlama |
| Hata düzeltme | Hamming(7,4) (FEC) | Tek bit hatasını onay beklemeden düzeltme |
| Güvenilirlik | Stop-and-Wait, Go-Back-N, Selective Repeat | Kaybolanı yeniden gönderme |
| Uygulama | Dosya aktarımı + SHA-256 | Dosyanın birebir aynı geldiğini kanıtlama |

### (4. slaytın içinde) — Manchester kodlama
- 1 = yüksek→düşük, 0 = düşük→yüksek. **Her bitin ortasında mutlaka bir geçiş var.**
- Neden? (1) Alıcı saati bu geçişlerden çıkarır, ayrı saat hattı gerekmez. (2) LED ortalamada yarı yanık →
  uzun "0" ya da "1" dizilerinde bile titreme/kayma olmaz.
- Bedeli: 1 bit = 2 çip → 10 kçip/s'de en fazla 5 kbit/s.

### Slayt 5 — Karşılaşılan sorunlar ve çözümler ★ (60 sn) — **hocaların en sevdiği kısım**
| Sorun | Çözüm |
|---|---|
| LM358 yavaş → yüksek ve düşük darbeler eşit uzunlukta çıkmıyor (±10 µs) | Alıcıda **asimetri telafisi**: önsözde darbe kısalmasını ölçüp düzeltme |
| ESP32 pinleri 3,3 V, LM358 çıkışı ~3,2 V — sınırda | 1k / 4,7k gerilim bölücü |
| Ortam ışığı yüksek kazançlı alıcıyı doyuruyor | Loş ortam, fotodiyot önünü gölgeleme, eşik trimpotu |
| Uzun mesafede sinyal çok küçük | Rf 10 kΩ → 100 kΩ → 1 MΩ, LED akımı ~25 → ~38 mA |
| Fotodiyot bacakları breadboard'a oturmuyor (lehim yok) | Aynı deliğe direnç bacağı "kama" |
| LED'i fotodiyota nişanlamak zor | **Sesli nişan aracı**: LED aç/kapa farkına göre bilgisayar bip sesi (ses tizleşince doğru açı) |

### Slayt 6–7 — Sonuçlar: hız ve ARQ ★ (90 sn)
Grafikler: `analiz/sekiller/t3_t4_hiz_modulasyon.png`, `analiz/sekiller/t6_arq_goodput.png`

| Deney | Sonuç |
|---|---|
| Temel bağlantı (10 kçip/s, 64 B) | BER = 0 (< 2·10⁻⁵), goodput **4429 bit/s** — teorik 4444'ün %99,7'si |
| Hız (T3/T4) | Manchester 35 kçip/s'ye kadar hatasız (**15,3 kbit/s**); NRZ-OOK 35 kçip/s (30,6 kbit/s) |
| ARQ, kayıpsız (T6, 64 B) | SW 3979, GBN 4424, SR 4424 bit/s |
| ARQ, %20 kayıp (32 B) | **SR 3090** > SW 2396 > GBN 2287 bit/s; hepsinde 30/30 teslim |
| Dosya aktarımı | 54,5 kB PNG, 4137 bit/s, **SHA-256 eşleşti**; %20 kayıpta da eşleşti |
| Mesafe (T1, Rf 1 MΩ) | **30 cm'de 10 kçip/s 100/100 hatasız**; 50 cm sınırda (nişan sabit tutulamadı) |

**Yorumlar (bunları kendi cümlelerinle söyle):**
- *Neden 4429 bit/s, 5000 değil?* Her çerçevede önsöz + başlık + CRC var: 64 / (3+3+64+2) ≈ %89 verim.
- *Kayıpsızken SW neden yavaş?* Her çerçeveden sonra onayı bekliyor; bekleme süresinde hat boş kalıyor.
  GBN ve SR pencere sayesinde beklemeden gönderiyor.
- *%20 kayıpta neden SR en iyi?* GBN bir çerçeve kaybolunca **ondan sonraki her şeyi** yeniden gönderiyor;
  SR **yalnızca kaybolanı** gönderiyor.
- *Hipotez H3 doğrulandı:* kayıpsız ve büyük çerçevede protokoller arası fark küçük (%11), küçük çerçevede büyük (%33).

### Slayt 8 — Dosya ve mesafe (40 sn)
SHA-256 eşleşmesi (dosya bit bit doğru), 30 cm'de hatasız, 50 cm sınırda (sorun mekanik nişan).

### Slayt 9 — Canlı demo (3 dk) — aşağıdaki 3. bölüm

### Slayt 10 — Sonuç ve gelecek çalışmalar (30 sn)
- Bütün katmanlar çalışıyor ve ölçüldü; dosya ışıkla, bit bit doğru taşınıyor.
- Sınırlar: mesafe (30 cm güvenilir), ortam ışığına duyarlılık, mekanik nişan.
- Gelecek: lens / optik filtre ile menzil, AC kuplaj (ortam ışığını süzmek), daha hızlı op-amp, lehimli/sabit düzenek.

---

## 3. Canlı demo senaryosu

**Evet, demoyu sen Arduino IDE'den yapacaksın.** Python gerekmiyor; her şey iki Seri Monitör penceresinden.

**Hazırlık (sunumdan önce, sınıfta, 10 dk):**
1. Kartları tak. Arduino IDE'yi **iki pencere** aç: birinde A'nın portu (bugün COM3), ötekinde B'nin (COM4).
   Port numaraları USB girişine göre değişebilir: B, `/esik` yazınca trimpot eşiğini gösteren karttır.
2. İki pencerede de **Seri Monitör**ü aç, hızı **115200 baud** yap.
3. LED'leri yerleştir: **B'nin LED'i → A'nın fotodiyotuna değsin** (A'nın alıcısı yalnız temasla çalışır).
   **A'nın LED'i → B'nin fotodiyotuna** değsin ya da çok yakın dursun. Yerini bulmak için B'de `/nisan 1`:
   B'nin LED'i yandığı anda doğru yer. USB takıp çıkarırken LED'ler kayar, her seferinde kontrol et.
4. Masayı pencereden uzak tut; gerekirse perdeyi kapat (bkz. 6).
5. **İki kartın EN (reset) düğmesine birer kez bas** (BOOT'a değil). Önceki ölçümlerden kalan ayarlar
   (ör. "sessiz mod") temizlenir. Sonra **iki kartta da** `/hiz 2000` ve `/arq sr` yaz.
   (Reset hızı 10000'e döndürür; sunum düzeneğinde 10000'de B kilitlenemedi, 2000'de 30/30 hatasız.)
6. **Işık kapağı:** LED–fotodiyot buluşma noktalarını kâğıtla örtüp perde/gölge kullan. B (1 MΩ) oda ışığına
   çok duyarlı: güneşli odada LED kapalıyken 1963 mV gördü, eşiğin çok üstünde → hiçbir şey çözülmedi.
7. Eşik kontrolü: A'da `/isik 0` iken B'de `/esik` → ortadaki sayı **~500 ve altı** olmalı; A'da `/isik 1`
   iken 1500–3134. İlk sayı (eşik) bu ikisinin **ortasında** olmalı (~1600–1900); değilse B'nin trimpotunu
   çevir (saat yönü tersi = yükselt, tur başına ~145 mV). Eşik alt seviyeye yakınsa B kenar sayar ama kilitlenemez.
8. Geri kanal: B'de `/isik 1`, A'da `/esik` → son rakam 1 olmalı (A'da G29–G30 = 470 Ω, eşik ~260 mV).
9. Deneme: A'da `merhaba` → B'de `ALINDI`, A'da `+ ONAY`. Sonra `/test 30` (~10 s sürer, el ile kesmeye yeter).

**Gösteri (4 adım, ~3 dk):**
1. **"Işık görülüyor mu?"** — B'nin penceresine `/nisan 1`, A'nınkine `/isik 1` yaz. A'nın LED'i sürekli yanar,
   B ışığı gördükçe **kendi LED'ini yakar**. Elini araya koy → B'nin LED'i söner. Sonra `/isik 0` ve `/nisan 0`.
   *"Alıcı, vericinin ışığını görüyor; elimle kesince göremiyor."*
2. **Mesaj gönder** — A'nın penceresine `merhaba` yaz, Enter. B'de `<- ALINDI #… merhaba` görünür,
   A'da `+ ONAY` gelir. *"Bu yazı şu an ışıkla gitti; karşı taraf aldığını yine ışıkla onayladı."*
3. **ARQ gösterisi (en etkileyici)** — A'ya `/test 30` yaz (30 mesaj gönderir). Gönderim sürerken **elini
   1–2 saniye ışığın önüne koy**: A'da `! … tekrar gonderildi` satırları akar. Sonunda
   `30/30 cerceve onaylandi, 0 basarisiz, N yeniden gonderim` yazar.
   *"Bağlantıyı kestim ama protokol kaybolan paketleri yeniden gönderdi; 30 mesajın hepsi ulaştı."*
4. **(İsteğe bağlı) Dosya + SHA-256** — Python'a güveniyorsan: iki Seri Monitörü **kapat**, `host` klasöründe
   `python deney.py dosya resim.png` çalıştır, sonda **SHA-256 eşleşti** yazısını göster. Zamanın ya da
   içinin rahat değilse bu adımı atla; slayt 8'de sonucu zaten anlatıyorsun.

**B planı (mutlaka hazırla):** Demoyu bir gün önce evde **telefonla videoya çek.** Sınıfta bir şey ters
giderse "canlı ortamda ışık koşulları farklı, aynı deneyi evde kaydettim" deyip videoyu oynat.
Bu tamamen kabul edilebilir bir durumdur; panik yapma.

---

## 4. Olası sorular ve cevaplar

**S: Neden Manchester? NRZ daha hızlı değil mi?**
C: Evet, NRZ-OOK aynı çip hızında iki kat bit taşıyor, ben de ölçtüm (35 kçip/s'de 30,6 kbit/s). Ama
Manchester'da her bitte geçiş olduğu için alıcı saati kendisi çıkarıyor ve LED ortalama parlaklığı sabit kalıyor.
Güvenilirlik için Manchester'ı varsayılan yaptım.

**S: CRC ile Hamming arasındaki fark ne?**
C: CRC hatayı **sezer** (bozuk çerçeveyi atarım, ARQ yeniden ister). Hamming(7,4) tek bit hatayı **düzeltir**,
ama her 4 bit için 3 fazla bit eklediği için hızı düşürür. Hata az olan kanalda CRC + ARQ daha verimli.

**S: BER nasıl ölçtün?**
C: Yükü bilinen bir sözde rastgele diziyle (PRBS-15) doldurdum; alıcı aynı diziyi üretip gelen her biti
karşılaştırıyor. Hata çıkmadığında %95 güvenli üst sınır olarak 3/N yazdım.

**S: Neden 50 cm'ye ulaşamadın?**
C: Işık mesafenin karesiyle zayıflıyor. 1 MΩ kazançla 50 cm'de sinyal anlık olarak 300 mV'a çıktı ama
LED'i elle o açıda sabit tutamadım; sorun elektronikte değil mekanik nişanda. Lens ya da sabit bir düzenekle
çözülebilir. *(Dürüst ve ölçüme dayalı bir cevap; savunmaya geçme.)*

**S: Yapay zekâ kullandın mı?**
C: Raporun yapay zekâ beyanı bölümündekiyle **aynı** cevabı ver. Kodu ve ölçümleri açıklayabildiğini
göstermek en güçlü cevap; bu rehberdeki her şeyi kendi cümlelerinle anlatabiliyor olman bunun kanıtı.

**S: Gerçek hayatta nerede kullanılır?**
C: Li-Fi (aydınlatma lambalarından internet), araçlar arası haberleşme (stop lambaları), hastane ve uçak gibi
radyonun istenmediği ortamlar, su altı haberleşmesi.

**S: Ortam ışığı neden sorun?**
C: Alıcı DC kuplajlı: lamba ışığı da fotodiyota akım ekliyor, yüksek kazançta yükseltecin çıkışını tavana
(doyuma) itiyor; LED'in küçük değişimi kayboluyor. Çözüm AC kuplaj ya da optik filtre.

---

## 5. Okula götürme kontrol listesi
- [ ] 2 ESP32 + 2 **veri** USB kablosu (şarj kablosu olmasın)
- [ ] 2 breadboard (taşırken kabloların çıkmaması için kutuda düz taşı)
- [ ] Yedek: 1 fotodiyot, 2 LED, birkaç 220 Ω ve 3,3k direnç, dişi-erkek kablolar
- [ ] Bilgisayar: Python + pyserial kurulu, proje klasörü, demo için küçük bir resim dosyası
- [ ] Demo videosu telefonda **ve** bilgisayarda
- [ ] Slaytlar USB bellekte de

## 6. Çalışma planı (sunuma kadar)
| Gün | Yapılacak |
|---|---|
| 1. gün | Bu rehberi oku; 1. ve 2. bölümü **sesli** anlatmayı dene |
| 2. gün | Slaytları bitir; 4. bölümdeki soruları kendi cümlelerinle cevapla |
| 3. gün | Demoyu baştan sona dene **ve videoya çek** |
| 4. gün | Saat tutarak tam prova (gerekirse birine dinlet) |
| Sunum günü | Erken git, 3. bölümdeki hazırlığı yap |
