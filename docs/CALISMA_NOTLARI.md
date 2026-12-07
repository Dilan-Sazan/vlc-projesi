# VLC Projesi: Sıfırdan Çalışma Notları

Bu notlar sunumu slayt slayt, hiçbir şey bilmiyormuş gibi anlatır. Her bölümün sonunda "Kendini kontrol et" soruları ve kısa cevapları var. Sunumdan önce cevapları kapatıp kendini dene.

## Büyük resim: Bu proje ne?

Elinde iki küçük bilgisayar kartı var: **ESP32 A** ve **ESP32 B**. Bunlar program çalıştırabilen, pinlerinden elektrik verip okuyabilen kartlar.

Amaç: **A'dan B'ye kablo ya da Wi-Fi olmadan, sadece ışıkla mesaj göndermek.**

- A'nın yanında bir **LED** var (küçük lamba).
- B'nin yanında bir **fotodiyot** var (ışığı algılayan parça, "elektronik göz").
- A, LED'i çok hızlı yakıp söndürür; B bu yanıp sönmeyi okuyup mesajı geri çıkarır.

Bunun adı **Görünür Işık Haberleşmesi**, İngilizcesi Visible Light Communication, kısaca **VLC**. (VLC medya oynatıcısıyla ilgisi yok.)

Projeyi özel yapan şey: **hazır kütüphane kullanılmadı.** Işığın nasıl yanıp söneceğinden mesajın doğru gelip gelmediğinin kontrolüne kadar her adım sıfırdan yazıldı ve ölçüldü. Kütüphane, başkasının yazdığı hazır kod paketi demektir.

## Slayt 1: Kapak

Söyleyeceğin:

> "Merhaba, ben Dilan. Projemde iki ESP32 kartı arasında LED ışığıyla veri gönderdim. Hazır kütüphane kullanmadan bütün adımları kendim yazdım. Sonunda canlı olarak da göstereceğim."

## Slayt 2: Neden ışık?

1. **Spektrum boş.** Wi-Fi, Bluetooth ve telefonlar radyo dalgası kullanır ve havada birbirine karışır (kalabalık bir yol gibi). Işık bambaşka, boş bir yol; kullanmak için izin gerekmez.
2. **Duvardan geçmez.** Wi-Fi yan daireye geçer, ışık odadan çıkmaz. Başkası dinleyemez, daha güvenlidir.
3. **Radyonun istenmediği yerler.** Hastane, uçak, su altı (radyo suda neredeyse gitmez, ışık gider). Ticari adı **Li-Fi**.

Hedef: ucuz parçalarla bunu sıfırdan kurmak ve her adımı ölçmek.

## Slayt 3: Temel fikir (en önemli slayt)

**1. Mesaj bitlere çevrilir.** Bilgisayar harf bilmez, sadece 0 ve 1 bilir. "A" harfi = 01000001. Bu rakamların her biri bir **bit**; 8 bit = 1 **bayt** = 1 harf. "merhaba" = 7 harf × 8 = 56 bit.

**2. LED yanıp söner.** En basit kural: LED yanık = 1, sönük = 0. LED saniyede 10.000 kez durum değiştirir; göz bunu göremez, sürekli yanıyor sanır. (Floresan lambalar da saniyede 100 kez titrer, fark etmeyiz.)

**3. Fotodiyot okur.** Fotodiyota ışık düşünce küçük bir akım geçer. B bu akımı izleyerek bitleri geri yazar, 8'erli gruplayıp harflere çevirir: ekranda "merhaba" belirir.

**Benzetme:** El feneriyle Mors alfabesi göndermek gibi; sadece binlerce kat hızlı ve okuyan insan değil devre.

### Kendini kontrol et

- **Bit nedir?** Bilginin en küçük parçası: 0 ya da 1. 8 bit bir harf eder.
- **LED yanıyorsa hangi bit gidiyor?** En basit kuralda 1 (sönükse 0).
- **Göz neden yanıp sönmeyi göremiyor?** LED saniyede binlerce kez değişiyor; göz bu kadar hızlı değişimi ayırt edemez, ortalamasını görür.

## Slayt 4: Sözlük

Sunumda okunmaz; "bu kelimeler sunumda geçecek" deyip geçilir. Ama sorular buradan gelir.

| Kelime | Basitçe |
|---|---|
| Bit | 0 ya da 1. |
| Çip | LED'in tek bir yanık ya da sönük anı. 10 kçip/s = saniyede 10.000 değişim. (Bilgisayar çipiyle ilgisi yok.) |
| Modülasyon | Bitleri ışığa çevirme kuralı (Mors'taki kısa-uzun kuralı gibi). |
| Fotodiyot | Işığın gözü; ışık düşünce akım üretir. |
| Op-amp | Yükselteç; küçük sinyali büyütür. |
| Eşik | Sınır çizgisi: üstü "ışık var", altı "ışık yok". |
| Çerçeve | Verinin paketlenmiş hâli. |
| CRC | Paketin bozulup bozulmadığını anlamaya yarayan kontrol sayısı. |
| ACK | "Aldım" mesajı (kargo teslim imzası gibi). |
| ARQ | ACK gelmezse paketi yeniden gönderme. |
| bit/s | Hız: saniyede kaç bit gidiyor. |
| SHA-256 | Dosyanın parmak izi. |

**Çip ile bit farkı:** Çip LED'in tek bir yanık/sönük anıdır. Bir bit göndermek için bazen birden fazla çip gerekir (Manchester'da 2).

## Slayt 5: Sistem (donanım)

Sinyal soldan sağa beş kutudan geçer:

**1. ESP32 A (beyin).** Mesajı bitlere çevirir; bir zamanlayıcıyla düzenli aralıklarla "LED yansın mı, sönsün mü?" kararı verir.

**2. 2N2222 transistör + LED (anahtar ve lamba).** ESP32'nin pini LED'i parlak yakacak kadar akım veremez. Transistör elektronik bir anahtardır: ESP32 küçük bir "aç" sinyali verir, transistör LED'e güçlü akımın (~38 mA) geçmesine izin verir. (Düğmeye hafifçe basıp büyük bir kapıyı açmak gibi.)

**3. Fotodiyot BPW34 + LM358 op-amp (göz ve büyüteç).** Fotodiyot ışığı çok küçük bir akıma çevirir; LM358 bunu okunabilir bir gerilime çevirip büyütür. Büyütme miktarını Rf direnci belirler:

- **10k**: az büyütür; LED fotodiyota değerse yeterli.
- **1M**: 100 kat fazla büyütür; uzaktaki zayıf ışığı görür ama oda ışığını da çok büyütür.

**4. Karşılaştırıcı (hakem).** LM358'in gerilimini eşikle kıyaslar: üstündeyse 1, altındaysa 0. Eşik **trimpotla** (tornavidayla çevrilen ayarlı direnç) ayarlanır.

**5. ESP32 B (okuyucu).** 1/0 değişimlerinin ne kadar sürdüğünü ölçer, bitleri ve harfleri geri çıkarır.

**Çift yön:** Her kartta hem LED hem fotodiyot var. A → B mesaj gider; B → A "aldım" (onay) döner. Demoda iki LED'i ayrı nişanlamanın sebebi bu.

> Soru: "Neden LED'i doğrudan ESP32'ye bağlamadın?"
> Cevap: "ESP32'nin pini LED'i parlak yakacak kadar akım veremiyor. Transistörü anahtar olarak kullandım; ESP32 sadece transistörü açıp kapatıyor, akımı transistör taşıyor."

### Kendini kontrol et

- **Transistör ne işe yarıyor?** Elektronik anahtar: ESP32'nin zayıf sinyaliyle LED'in güçlü akımını açıp kapatıyor.
- **Op-amp neden gerekli?** Fotodiyotun akımı ESP32'nin okuyamayacağı kadar küçük; op-amp onu okunabilir bir gerilime büyütüyor.
- **Eşik çok aşağıda olursa ne olur?** Oda ışığı bile eşiği aşar; alıcı hep "ışık var" sanır ve LED'in yanıp sönmesini ayırt edemez. (Demo provasında bu oldu: eşik 718, oda ışığı 1133'tü. Eşik 1641'e çıkınca çalıştı.)

## Slayt 6: Manchester kodlama

**Sorun: "yanık = 1, sönük = 0" (NRZ-OOK) neden yetmiyor?**

1. **Sayamamak.** "11111111" gönderirken LED 8 bit boyunca hiç değişmeden yanık kalır. B "uzun süre ışık vardı" görür ama kaç bit olduğunu ancak A'nın hızını tam bilirse çıkarabilir; iki kartın saatleri de hep biraz farklıdır. (Biri durmadan "aaaaaaa" derse kaç "a" olduğunu sayamazsın.)
2. **Oda ışığıyla karışmak.** Uzun süre yanık kalan LED oda ışığından zor ayırt edilir.

**Çözüm: Manchester.** Her bit iki çipe bölünür:

- **1** = önce yanık, sonra sönük
- **0** = önce sönük, sonra yanık

Her bitin ortasında mutlaka bir geçiş vardır; LED hiçbir zaman uzun süre aynı durumda kalmaz.

**Faydası:** Alıcı düzenli geçişlerden göndericinin hızını kendisi öğrenir ve her bitte kendini düzeltir (müzikte ritmi yakalamak gibi). Sabit oda ışığından da ayırt edilir.

**Bedeli:** Bir bit = iki çip. 10.000 çip/s ile en fazla 5.000 bit/s. Hız yarıya iner, güvenilirlik artar.

> Soru: "Neden Manchester seçtin?"
> Cevap: "Her bitte bir geçiş olduğu için alıcı saati sinyalden kendisi çıkarıyor; iki kartın saatinin tam eşit olması gerekmiyor. Bedeli hızın yarıya inmesi."

> Soru: "Başka yöntem denedin mi?"
> Cevap: "Üç yöntem: Manchester, NRZ-OOK ve 4-PPM. NRZ-OOK iki kat hızlı ama daha az güvenilir."

## Slayt 7: Çerçeve (paket)

Mektubu zarfa koyup adres yazmak gibi: veri çıplak gönderilmez, başına ve sonuna yardımcı bilgiler eklenir.

| Kutu | İçinde | Ne işe yarıyor |
|---|---|---|
| Önsöz | AA AA | "Uyan, mesaj geliyor." AA = 10101010, düzenli yanıp sönme; alıcı göndericinin hızını ölçer (şarkıdan önce "bir, iki, üç, dört" demek gibi). |
| Başlangıç | 7E | "Veri tam şimdi başlıyor." |
| Tür | 1 bayt | Veri mi, onay mı? |
| Sıra no | 1 bayt | Kaçıncı paket; tekrar gelirse "bunu zaten almıştım" denebilsin. |
| Uzunluk | 1 bayt | İçinde kaç bayt veri var. |
| Veri | 0–64 bayt | Asıl mesaj, ör. "merhaba". |
| CRC | 2 bayt | Bozulma kontrolü. |

**CRC:** A veri üzerinde bir hesap yapıp sonucu paketin sonuna ekler. B aynı hesabı yapar: sonuç aynıysa paket sağlam, farklıysa bozuk ve çöpe gider. Benzetme: TC kimlik numarasının son hanesi bir kontrol hanesidir; bir rakamı yanlış yazarsan sistem "geçersiz" der.

**Örnek:** "merhaba" 7 bayt + yardımcı bilgiler 8 bayt = 15 bayt. Bu yüzden ölçülen hız teorik 5000'den düşük çıkar.

### Kendini kontrol et

- **Manchester'da 0 nasıl gönderiliyor?** Önce sönük, sonra yanık.
- **Manchester'ın hız bedeli ne?** Her bit iki çip sürdüğü için bit hızı çip hızının yarısı.
- **Önsöz ne işe yarıyor?** Alıcıyı uyandırır ve göndericinin hızını ölçmesini sağlar (ayrıca LM358'in yarattığı asimetriyi ölçmeye de yarar, bkz. Slayt 10).
- **CRC tutmazsa alıcı ne yapar?** Paketi atar ve onay göndermez; A onay alamayınca paketi yeniden gönderir.

## Slayt 8: Protokol katmanları

Katman: büyük işi küçük görevlere bölüp üst üste dizmek. Kargo şirketi gibi: şoför taşır, depo hasar kontrolü yapar, müşteri hizmetleri kaybolanı yeniden yollar.

| Katman | Kargo karşılığı | Projede |
|---|---|---|
| Fiziksel | Kamyon | Bitleri ışığa çevirmek (Manchester) |
| Senkronizasyon | Teslimatçının ritmi | Önsözden hızı öğrenmek |
| Çerçeve | Zarf ve etiket | Veriyi pakete koymak |
| Hata sezme | Hasar kontrolü | CRC |
| Hata düzeltme | Küçük hasarı yerinde onarmak | Hamming(7,4) |
| Güvenilirlik | Kaybolanı yeniden yollamak | ARQ |
| Uygulama | Müşteri | Dosya göndermek, SHA-256 ile doğrulamak |

**Hamming(7,4):** Her 4 bit veriye 3 kontrol biti eklenir (toplam 7). 7 bitten herhangi biri bozulursa alıcı hangisi olduğunu bulup düzeltir. Bedeli: %75 fazla bit, hız düşer. Bu yüzden isteğe bağlı (`/fec 0|1`; FEC = ileri hata düzeltme).

Her şey iki kez yazıldı: ESP32'de C++, bilgisayarda Python (karşılaştırma için referans).

> Soru: "CRC ile Hamming farkı ne?"
> Cevap: "CRC hatayı sezer ama düzeltemez, paket yeniden gönderilir. Hamming tek bit hatasını düzeltir, yeniden göndermeye gerek kalmaz ama fazladan bit harcar."

## Slayt 9: ARQ (onay gelmezse yeniden gönder)

Işık yolda kesilebilir: el, kayan LED, güneş. Paket ya ulaşmaz ya bozuk ulaşır; A bunu bilemez. ARQ (Automatic Repeat reQuest):

1. A paketi gönderir ve onay bekler.
2. B doğru aldıysa (CRC tuttuysa) kendi LED'iyle ACK gönderir.
3. ACK süresinde gelmezse A paketi tekrar gönderir; en fazla 10 deneme.

Ekrandaki satırlar:

- `! zaman asimi #0`: onay süresinde gelmedi
- `! #0 tekrar gonderildi (deneme 2/10)`: tekrar gönderdi
- `X #0 BASARISIZ`: 10 denemede de olmadı
- `+ ONAY #0`: başarılı

Üç yöntem (6 paket, 2 numara kayboluyor):

- **Stop-and-Wait:** Her paketten sonra durup onay bekler. Basit ama yavaş; ışık çoğu zaman boşta.
- **Go-Back-N:** Beklemeden 4 paket gönderir (pencere = 4). 2 kaybolursa 2, 3, 4, 5'in hepsini tekrar gönderir.
- **Selective Repeat:** Beklemeden 4 paket gönderir; yalnız 2'yi tekrar gönderir. En verimlisi. Demodaki `/arq sr` bu.

**Pencere = 4:** A onay beklemeden aynı anda en fazla 4 paketi yolda tutabilir.

> Soru: "Hangisi en iyi?"
> Cevap: "Kayıp yokken Go-Back-N ile Selective Repeat eşit, ikisi de Stop-and-Wait'ten hızlı. Kayıp arttıkça Selective Repeat öne geçiyor; %20 kayıpta en hızlısı SR'ydi."

### Kendini kontrol et

- **Hamming ile CRC farkı?** CRC sezer, Hamming tek bit hatasını düzeltir.
- **ACK gelmezse A ne yapar?** Süre dolunca paketi tekrar gönderir; 10 denemede olmazsa BAŞARISIZ der.
- **Go-Back-N ile Selective Repeat farkı?** GBN kayıptan sonraki her şeyi, SR yalnız kaybolanı tekrar gönderir.
- **Demoda neden `/arq sr`?** Selective Repeat'i açmak için; en verimli yöntem bu ve el ile kesince yalnız kaybolanlar tekrar gönderilir.

## Slayt 10: Sorunlar ve çözümler

**1. LM358 yavaş → asimetri telafisi.** LM358 LED yanınca hemen yükselmiyor, sönünce hemen düşmüyor; "yanık" süreler ~10 µs kısa, "sönük" süreler uzun ölçülüyor. Hız artınca bitler karışıyor. Çözüm: önsözde yanık ve sönük süreler eşit olmalı; B önsözü ölçüp hatanın miktarını öğreniyor ve mesajın geri kalanında telafi ediyor. Sonuç: telafisiz 30 kçip/s'de çöken Manchester, telafiyle 35 kçip/s'ye kadar hatasız.

**2. LM358 çıkışı ~3,2 V, ESP32 sınırda (~3,3 V) → gerilim bölücü.** 1k ve 4,7k dirençle gerilimin bir kısmı "yolda bırakılarak" güvenli seviyeye düşürüldü.

**3. Uzakta sinyal küçük → Rf 10k → 1M, LED akımı 25 → 38 mA.** Alıcıda 100 kat fazla büyütme, vericide daha parlak ışık. Sonuç: 30 cm'de hatasız.

**4. Oda ışığı yükselteci doyuruyor → gölge, kâğıt kapak, trimpotla eşik.** 1M oda ışığını da büyütür; güneşte çıkış tavana dayanır (doyma). Benzetme: ağzına kadar dolu bardağa su eklersen fark görmezsin. Çözüm: perde, kâğıtla örtmek (1963 → ~500 mV), eşiği ışık var ile ışık yok seviyelerinin ortasına almak.

**5. Fotodiyot bacakları oturmuyor → direnç bacağı kama.** İnce bacaklar delikte tutunmuyordu, lehim yoktu; aynı deliğe direnç bacağı sokup sıkıştırıldı.

**6. LED'i nişanlamak zor → sesli nişan aracı (`nisan.py`).** Sinyal güçlendikçe bilgisayardan gelen bip sesi incelir; kulakla doğru açı bulunur.

> Soru: "Oda ışığı sorununu kalıcı nasıl çözersin?"
> Cevap: "AC kuplajla. Oda ışığı sabit, LED hızla yanıp sönüyor. Sabit sinyali süzen bir kondansatör eklenirse yalnız yanıp sönen kısım geçer."

> Soru: "Demoda neden 2000 çip/s?"
> Cevap: "1M dirençli alıcı hassas ama yavaş; güçlü ışıkta yükselteç doyuyor ve yüksek hızda geçişleri yakalayamıyor. Sunum ortamında güvenli olsun diye hızı düşürdüm. 10.000 çip/s ölçümlerini temasta ve 30 cm'de yaptım."

### Kendini kontrol et

- **Doyma ne demek?** Yükseltecin çıkışının tavana dayanması; dolu bardağa su eklemek gibi, LED'in eklediği ışık artık görünmez.
- **Rf'yi 1M'a çıkarmanın faydası ve zararı?** Fayda: 100 kat büyütme, uzaktaki zayıf ışık görülür. Zarar: oda ışığı da büyür (doyma) ve alıcı yavaşlar.
- **Asimetri telafisinde B hatanın miktarını nereden öğreniyor?** Önsözden: orada yanık ve sönük süreler eşit olmalı; aradaki fark hatanın kendisi.

## Slayt 11: Hız ve modülasyon

**Grafiği okumak:** Yatay eksen çip hızı (sağa gittikçe LED daha hızlı yanıp söner). Dikey eksen bit/s (yukarısı iyi). Çizgi aşağı düşüyorsa o hızda hatalar başlamış, iletim çökmüş demektir. Ölçümler LED fotodiyota değerken yapıldı.

- **NRZ-OOK:** Her çip 1 bit; en hızlısı, 35 kçip/s'de 30,6 kbit/s.
- **Manchester:** Her bit 2 çip; yarısı, 35 kçip/s'de 15,3 kbit/s; daha güvenilir.
- **4-PPM:** 4 çiplik aralıkta LED yalnız bir çipte yanar; hangisinde yandığı 2 bit taşır. Hızı Manchester'la aynı, az ışık harcar.
- **Gri çizgi:** Telafisiz Manchester, 30 kçip/s'de çöküyor; asimetri telafisinin işe yaradığının kanıtı.

**4429 bit/s (10 kçip/s, Manchester):** Ham hız 5000; her pakette önsöz, başlık ve CRC olduğu için 64 baytlık veride teorik sınır 4444. Ölçülen 4429 = %99,7. BER = 0 (Bit Error Rate: gönderilen bitlerin kaçta kaçı yanlış geldi). Saniyede ~550 harf.

> Soru: "Neden tam 5000 değil de 4429?"
> Cevap: "Manchester'da her bit iki çip, ham hız 5000. Her çerçevede önsöz, başlık ve CRC var; 64 baytlık veride teorik sınır 4444. Ben 4429 ölçtüm, %99,7."

## Slayt 12: ARQ karşılaştırması

| | Stop-and-Wait | Go-Back-N | Selective Repeat |
|---|---|---|---|
| 16 B paket | 2480 bit/s | 3296 | 3296 |
| 64 B paket | 3979 bit/s | 4424 | 4424 |

- **Kayıp yokken GBN = SR > SW:** Kayıp yoksa "neyi tekrar göndereceğim" sorusu oluşmaz; ikisi de beklemeden gönderdiği için SW'den hızlı.
- **%20 kayıp: SR 3090, SW 2396, GBN 2287 bit/s.** Kayıp `/kayip 20` ile yapay eklendi (her 5 paketten 1'i rastgele "alınmamış" sayılır; kontrollü ve tekrarlanabilir). SR yalnız kaybolanı tekrarladığı için en hızlı; GBN boşa çok tekrar yaptığı için SW'nin bile gerisinde. Üçünde de 30/30 teslim.
- **H3 doğrulandı:** Başta konan 3. hipotez: "Fark küçük pakette büyük, büyük pakette küçük olur." 16 B'de %33, 64 B'de %11. Sebep: SW her pakette aynı süre bekler; küçük pakette bu bekleme toplam sürenin büyük kısmıdır. (Her yolculukta 5 dakika kırmızı ışık: 10 dakikalık yolda çok, 2 saatlik yolda önemsiz.)

## Slayt 13: Dosya ve mesafe

**SHA-256, dosya aktarımı:** 54,5 kB'lık bir PNG resim 4137 bit/s ile (~1 dk 45 sn) gönderildi. SHA-256 dosyanın parmak izidir: tek bit değişse tamamen değişir. Gönderilen ve gelen dosyanın parmak izi birebir aynı çıktı. %20 kayıpla üç ARQ yönteminde de eşleşti.

**30 cm:** Rf 1M, 10 kçip/s, 100/100 paket hatasız, 3307 bit/s, BER = 0. (4429'dan düşük çünkü paketler küçüktü, 16 B; ek yük oranı büyük.)

**50 cm, sınırda:** Sinyal anlık olarak yeterli seviyeye çıktı ama LED elle o açıda sabit tutulamadı. Sorun elektronik değil mekanik.

> Soru: "Mesafeyi nasıl artırırsın?"
> Cevap: "Işığı toplayan bir lens, LED ve fotodiyotu sabitleyen bir düzenek ve oda ışığını süzen AC kuplaj. 50 cm'de sinyal anlık olarak yeterliydi."

### Kendini kontrol et

- **Grafikte çizgi düşüyorsa ne demek?** O hızda hatalar başladı, iletim çöktü.
- **4429 neden 5000 değil?** Paketteki yardımcı baytlar (önsöz, başlık, CRC) faydalı veri değil; teorik sınır 4444.
- **Kayıp yokken GBN ile SR neden aynı?** Hiç tekrar gerekmediği için farkları ortaya çıkmıyor; ikisi de pencereyle beklemeden gönderiyor.
- **SHA-256 neyi kanıtlıyor?** Dosyanın tek bit bile değişmeden geldiğini.
- **50 cm neden olmadı?** LED elle doğru açıda sabit tutulamadı; elektronik yeterliydi, mekanik değildi.

## Slayt 14: Canlı demo

**Hazırlık (seyirci görmeden):**

1. Perdeyi kapat ya da pencereden uzak dur; fotodiyotları kâğıtla ört.
2. Kartları tak; Arduino IDE'de iki Seri Monitör aç (A solda, B sağda, 115200).
3. İki karta da `/hiz 2000` ve `/arq sr` yaz.
4. Bir kez `merhaba` yazıp `+ ONAY` geldiğini kontrol et.

**Adım 1, ışık görülüyor mu?** B'ye `/nisan 1`, A'ya `/isik 1`. B ışığı gördükçe kendi LED'ini yakar; elini araya koyunca söner. Bitince A'ya `/isik 0`, B'ye `/nisan 0`.

> "Alıcı vericinin ışığını görüyor; elimle kesince göremiyor."

**Adım 2, mesaj.** A'ya `merhaba`. Sağda `<- ALINDI #0 (7 B, cip 500 us): merhaba`, solda `+ ONAY #0 (1 deneme, 185 ms)`. Anlamı: 0 numaralı paket, 7 bayt, çip 500 mikrosaniye; onay ışıkla geri geldi, ilk denemede, gidiş-dönüş 0,185 saniye. Türkçe karakter (ü, ş, ğ) kullanma.

> "A'dan 'merhaba' gönderiyorum. B'de belirdi; solda ONAY yazıyor, B 'aldım' cevabını kendi LED'iyle geri gönderdi."

**Adım 3, ARQ.** A'ya `/test 30` (~10 saniye). Bu sırada 1–2 saniye elini ışığın önüne koy. Solda "zaman asimi" ve "tekrar gonderildi" satırları akar.

> "30 paket gönderiyorum ve elimle ışığı kesiyorum. Kaybolanlar otomatik olarak tekrar gönderiliyor."

**Adım 4, sonuç.** `30/30 cerceve onaylandi, 0 basarisiz, N yeniden gonderim` satırını göster.

> "30 paketin 30'u ulaştı; ışığı kestiğim hâlde hiçbiri kaybolmadı."

**Ters giderse:** "Işık koşulları evdekinden farklı, aynı deneyi evde kaydettim" de ve yedek videoyu oynat. Önce bir kez LED'lere bakıp tekrar `merhaba` dene; olmazsa uğraşma, videoya geç.

## Slayt 15: Sonuç

- **Ne başardım:** "Fiziksel katmandan dosya aktarımına kadar bütün katmanları kendim yazdım. Temasta saniyede 4,4 kilobit hatasız, 30 cm'de hatasız iletim yaptım; bir dosyayı ışıkla gönderip SHA-256 ile doğruladım."
- **Sınırlar:** "Menzil 30 cm, sistem oda ışığına duyarlı, LED'ler elle nişanlanıyor."
- **Sonraki adımlar:** "Lens ve optik filtre ile menzil, AC kuplajla oda ışığını süzmek, daha hızlı op-amp ve lehimli sabit düzenek."

Optik filtre: yalnız LED'in rengindeki ışığı geçiren renkli cam; güneş ışığının çoğunu keser. Daha hızlı op-amp: LM358'in yavaşlığını ve asimetriyi azaltır.

Kapanış: "Dinlediğiniz için teşekkür ederim. Sorularınızı alabilirim."

## Hikâyenin özeti

1. **Ne?** Işıkla mesaj göndermek (Slayt 1–3)
2. **Nasıl?** Donanım → Manchester → paket → katmanlar → ARQ (Slayt 4–9)
3. **Zorluklar?** Gerçek sorunlar ve çözümleri (Slayt 10)
4. **Ne kadar iyi?** Ölçülmüş sonuçlar (Slayt 11–13)
5. **Kanıt?** Canlı demo (Slayt 14)
