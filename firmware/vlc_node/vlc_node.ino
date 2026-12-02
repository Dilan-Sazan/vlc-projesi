// VLC dugum yazilimi (ESP32, Arduino IDE)
//
// Iki karta da ayni sketch yuklenir. Seri pencereye yazilan duz metin bir DATA cercevesi
// olarak isikla gonderilir; karsi kart cerceveyi alip CRC'yi denetler ve metni yazdirir.
//
// ARQ protokolleri (tek bir pencereli gonderici/alici motoru):
//   Stop-and-Wait (sw)   : pencere 1. Her cerceve onaylanmadan sonraki gonderilmez.
//   Go-Back-N (gbn)      : pencere N, toplu (kumulatif) ACK. Alici yalniz sirayla gelen cerceveyi
//                          kabul eder; en eski cercevenin suresi dolunca bekleyenlerin hepsi tekrar gider.
//   Selective Repeat (sr): pencere N, cerceve basina ACK. Alici sira disi cerceveleri tamponlar;
//                          yalnizca suresi dolan cerceve tekrar gider.
// ACK cercevesinin sira alani: sw/gbn'de "sirayla alinan son cerceve", sr'de "alinan cerceve".
//
// Seri port (115200 baud, satir sonu: Yeni Satir / NL):
//   <metin>            -> metni gonder (en fazla 64 bayt)
//   /hex <onaltilik>   -> ikili yuk gonder (en fazla 64 bayt = 128 hane; dosya aktarimi icin)
//   /arq sw|gbn|sr|yok -> ARQ protokolu (yok = onaysiz tek atis); iki kartta da ayni secilmeli
//   /pencere <1..8>    -> gbn/sr pencere boyu (yalniz gonderende onemli)
//   /test <n> [boyut]  -> n adet [boyut] baytlik deneme cercevesi gonder, sure ve verimi yazdir
//   /kayip <yuzde>     -> alinan cercevelerin %'sini bilerek at (kanal kaybi benzetimi)
//   /sessiz 0|1        -> cerceve basina satirlari kapat (olcumde seri port yukunu azaltir)
//   /sifirla           -> sira numaralarini ve sayaclari sifirla (iki kartta da yapin)
//   /stat, /info       -> sayaclar / ayarlar
//   /mod man|ook|ppm   -> modulasyon: Manchester / NRZ-OOK / 4-PPM (iki kartta da ayni olmali)
//   /fec 0|1           -> Hamming(7,4) FEC (iki kartta da ayni olmali)
//   /hiz <cip/s>       -> verici cip hizi (alici hizi onsozden kendisi bulur)
//   /isik 1|0          -> LED surekli yanik/sonuk (hizalama icin)
//   /olc               -> D26 gerilimini olc (tani; kart yeniden baslar)
//   /selftest          -> protokol oz-testi
//
// Olcum komutlari (Python test yurutucusu icin; '@' ile baslayan satirlar makine tarafindan okunur):
//   /log 0|1           -> her onayda "@ACK,sira,deneme,rtt_us", onaysiz kalan cercevede "@FAIL,sira",
//                         test sonunda "@TEST,..."; alici tarafta teslim edilen her yuk "@RX,sira,uzunluk,onaltilik"
//   /ber tx <adet> <boyut> -> PRBS-15 yuklu <adet> cerceveyi onaysiz, arka arkaya gonder ("@BERTX,...")
//   /ber rx <boyut>    -> BER sayaclarini sifirla; gelen cercevelerin yukunu PRBS-15 ile bit bit karsilastir
//   /ber sonuc         -> "@BER,saglam,crc_hatali,uzunluk_hatali,baslik_hatali,bit,bit_hatasi,fec_duzeltme"
//   /adc <n>           -> yukseltec cikisini n kez ornekle: "@ADC,n,ortalama_mV,std_mV"

#include "config.h"
#include "src/frame.h"
#include "src/manchester.h"
#include "src/phy.h"
#include "src/selftest.h"

static String line;
static vlc::VlcRx rx;
static bool fec = false;
static vlc::Mod mod = vlc::MOD_MANCHESTER;
static const char* const kModNames[] = {"Manchester", "NRZ-OOK", "4-PPM"};
static bool quiet = false;
static uint8_t frameBits[vlc::kMaxFrameBytes];
static uint32_t txFrames = 0, rxOk = 0, rxBadCrc = 0, rxBadHeader = 0;

// ---------------------------------------------------------------- ARQ ayarlari
enum ArqMode : uint8_t { ARQ_NONE, ARQ_SW, ARQ_GBN, ARQ_SR };
static const char* const kModeNames[] = {"yok", "Stop-and-Wait", "Go-Back-N", "Selective Repeat"};
static ArqMode arqMode = ARQ_SW;
static constexpr uint8_t kMaxWindow = 8;  // tampon boyutu; 8 bit sira alaninda SR icin 128'e kadar guvenli
static uint8_t windowCfg = 4;             // gbn/sr pencere boyu
static constexpr uint8_t kMaxTries = 10;
static constexpr uint32_t kTurnaroundMs = 20;
static uint8_t lossPercent = 0;
static bool logMode = false;  // '@' satirlari
static bool aimMode = false;  // /nisan: karttaki LED (GPIO2) alici dijital seviyesini gosterir

// BER olcumu (PRBS-15 yuk)
static bool berRx = false;
static uint8_t berLen = 64;
static uint32_t berOk = 0, berBad = 0, berLenErr = 0, berHdrStart = 0, berErrBits = 0, berCorrected = 0;
static uint64_t berBits = 0;
static uint8_t berNextSeq = 0;  // bozuk cercevede sira alani da bozulabilir; beklenen sira yedek olarak denenir
static uint32_t berTxRemaining = 0, berTxCount = 0, berTxStartMs = 0;
static uint8_t berTxLen = 64, berTxSeq = 0;
static bool berTxActive = false;

static uint8_t windowSize() { return arqMode == ARQ_SW ? 1 : windowCfg; }
static inline uint8_t seqDiff(uint8_t a, uint8_t b) { return (uint8_t)(a - b); }

// ---------------------------------------------------------------- Istatistik
static uint32_t arqDelivered = 0, arqRetrans = 0, arqFailed = 0;
static uint64_t arqRttSumMs = 0;
static uint32_t rxDelivered = 0, rxDuplicates = 0, rxOutOfOrder = 0, rxDropped = 0;

// ---------------------------------------------------------------- Gonderici durumu
struct Slot {
  uint8_t len;
  uint8_t data[vlc::kMaxPayload];
  bool acked, needSend, sent;
  uint8_t tries;
  uint32_t sentAtMs, firstSentAtMs, timeoutMs;
  uint32_t firstSentAtUs;
};
static Slot slots[kMaxWindow];
static uint8_t sndBase = 0, sndNext = 0;  // bekleyen cerceveler: [sndBase, sndNext)
// (makro: Arduino on-islemcisi Slot& donduren fonksiyonlarin prototipini struct tanimindan once ekliyor)
#define slotOf(seq) (slots[(uint8_t)(seq) % kMaxWindow])
static uint8_t outstanding() { return seqDiff(sndNext, sndBase); }

struct OutMsg {
  uint8_t len;
  uint8_t data[vlc::kMaxPayload];
};
static constexpr int kQueueLen = 16;
static OutMsg outQueue[kQueueLen];
static int qHead = 0, qCount = 0;

// /test durumu
static uint32_t testRemaining = 0, testCount = 0, testStartMs = 0;
static uint32_t testDeliveredStart = 0, testFailedStart = 0, testRetransStart = 0;
static uint8_t testLen = 32;
static bool testRunning = false;

// ---------------------------------------------------------------- Alici durumu
static bool rxSynced = false;
static uint8_t rcvBase = 0;  // sw/gbn: beklenen sira; sr: pencere tabani
static bool rcvHave[kMaxWindow];
static uint8_t rcvLen[kMaxWindow];
static uint8_t rcvBuf[kMaxWindow][vlc::kMaxPayload];

static constexpr int kAckQueueLen = 16;
static uint8_t ackQueue[kAckQueueLen];
static int ackHead = 0, ackCount = 0;

// ================================================================ Yardimcilar
static uint32_t airtimeMs(size_t nbits) {
  return (uint32_t)((vlc::slotCount(mod, nbits) * 1000ull) / vlc::phy::chipRate()) + 1;
}

static uint32_t ackAirtimeMs() {
  return airtimeMs((vlc::kPreambleLen + 1) * 8 + (vlc::kHeaderLen + 2) * (fec ? 14 : 8));
}

// Ham cerceve gonderimi (gonderici bos olmali); donus: havada kalma suresi (ms), hata halinde 0.
static uint32_t sendFrame(uint8_t type, uint8_t seq, const uint8_t* payload, uint8_t len) {
  size_t nbits = vlc::buildFrameBits(type, seq, payload, len, fec, frameBits);
  if (!nbits || !vlc::phy::sendBits(frameBits, nbits, mod)) return 0;
  txFrames++;
  return airtimeMs(nbits);
}

static void queueAck(uint8_t seq) {
  if (ackCount == kAckQueueLen) return;  // doluysa atilir; gonderici zaman asimiyla toparlar
  ackQueue[(ackHead + ackCount) % kAckQueueLen] = seq;
  ackCount++;
}

static void resetArq() {
  sndBase = sndNext = 0;
  for (auto& s : slots) s = Slot{};
  qHead = qCount = 0;
  ackHead = ackCount = 0;
  rxSynced = false;
  rcvBase = 0;
  memset(rcvHave, 0, sizeof(rcvHave));
  testRunning = false;
  testRemaining = 0;
  arqDelivered = arqRetrans = arqFailed = 0;
  arqRttSumMs = 0;
  rxDelivered = rxDuplicates = rxOutOfOrder = rxDropped = 0;
  txFrames = rxOk = rxBadCrc = rxBadHeader = 0;
}

// ================================================================ BER olcumu
// PRBS-15 (x^15 + x^14 + 1); her cercevenin baslangic durumu sira numarasindan turetilir.
static void prbsFill(uint8_t seq, uint8_t* out, uint8_t len) {
  uint16_t st = (uint16_t)(((seq + 1u) * 0x2F1u) & 0x7FFF);
  for (uint8_t i = 0; i < len; i++) {
    uint8_t b = 0;
    for (int k = 0; k < 8; k++) {
      uint8_t bit = ((st >> 14) ^ (st >> 13)) & 1;
      st = (uint16_t)(((st << 1) | bit) & 0x7FFF);
      b = (uint8_t)((b << 1) | bit);
    }
    out[i] = b;
  }
}

static uint32_t prbsErrors(uint8_t seq, const uint8_t* data, uint8_t len) {
  uint8_t ref[vlc::kMaxPayload];
  prbsFill(seq, ref, len);
  uint32_t e = 0;
  for (uint8_t i = 0; i < len; i++) e += __builtin_popcount((unsigned)(ref[i] ^ data[i]));
  return e;
}

static void berAccount(const vlc::FrameReceiver& f, bool crcOk) {
  if (crcOk) berOk++; else berBad++;
  if (f.length() != berLen) {
    berLenErr++;
    return;
  }
  uint32_t e = prbsErrors(f.seq(), f.payload(), berLen);
  if (!crcOk && f.seq() != berNextSeq) {  // sira alani bozulmus olabilir
    uint32_t e2 = prbsErrors(berNextSeq, f.payload(), berLen);
    if (e2 < e) e = e2;
  }
  berErrBits += e;
  berBits += (uint64_t)berLen * 8;
  berCorrected += f.corrected();
  berNextSeq = (uint8_t)((crcOk ? f.seq() : berNextSeq) + 1);
}

static void serviceBerTx() {
  if (!berTxActive || vlc::phy::txBusy()) return;
  if (!berTxRemaining) {
    berTxActive = false;
    Serial.printf("@BERTX,%u,%u,%u\n", (unsigned)berTxCount, berTxLen, (unsigned)(millis() - berTxStartMs));
    return;
  }
  uint8_t buf[vlc::kMaxPayload];
  prbsFill(berTxSeq, buf, berTxLen);
  if (sendFrame(vlc::kTypeData, berTxSeq, buf, berTxLen)) {
    berTxSeq++;
    berTxRemaining--;
  }
}

// ================================================================ Gonderici mantigi
static void transmitSlot(uint8_t seq) {
  Slot& s = slotOf(seq);
  uint32_t air = sendFrame(vlc::kTypeData, seq, s.data, s.len);
  if (!air) return;  // gonderici mesgul; bir sonraki turda tekrar denenir
  s.needSend = false;
  s.sent = true;
  s.tries++;
  s.sentAtMs = millis();
  if (s.tries == 1) {
    s.firstSentAtMs = s.sentAtMs;
    s.firstSentAtUs = micros();
  }
  s.timeoutMs = air + 2 * ackAirtimeMs() + kTurnaroundMs;
  if (s.tries > 1) {
    arqRetrans++;
    if (!quiet) Serial.printf("   ! #%u tekrar gonderildi (deneme %u/%u)\n", seq, s.tries, kMaxTries);
  } else if (!quiet) {
    Serial.printf("-> GONDERILDI #%u (%u B, ~%u ms): ", seq, s.len, (unsigned)air);
    Serial.write(s.data, s.len);
    Serial.println(arqMode == ARQ_NONE ? "" : "  [onay bekleniyor]");
  }
}

static void frameDone(uint8_t seq, bool ok) {
  Slot& s = slotOf(seq);
  s.acked = true;
  if (ok) {
    uint32_t rtt = millis() - s.firstSentAtMs;
    arqDelivered++;
    arqRttSumMs += rtt;
    if (logMode) Serial.printf("@ACK,%u,%u,%u\n", seq, s.tries, (unsigned)(micros() - s.firstSentAtUs));
    if (!quiet) Serial.printf("   + ONAY #%u (%u deneme, %u ms)\n", seq, s.tries, (unsigned)rtt);
  } else {
    arqFailed++;
    if (logMode) Serial.printf("@FAIL,%u\n", seq);
    Serial.printf("   X #%u BASARISIZ: %u denemede onay gelmedi (isik hizali mi?)\n", seq, s.tries);
  }
}

static void slideWindow() {
  while (sndBase != sndNext && slotOf(sndBase).acked) sndBase++;
}

// Kuyruktan (ya da /test uretecinden) bir sonraki yuku alir.
static bool nextPayload(uint8_t* data, uint8_t* len) {
  if (qCount) {
    const OutMsg& m = outQueue[qHead];
    memcpy(data, m.data, m.len);
    *len = m.len;
    qHead = (qHead + 1) % kQueueLen;
    qCount--;
    return true;
  }
  if (testRemaining) {
    uint32_t idx = testCount - testRemaining;
    char head[8];
    int k = snprintf(head, sizeof(head), "T%04u ", (unsigned)(idx % 10000));
    memcpy(data, head, k);
    for (int i = k; i < testLen; i++) data[i] = (uint8_t)('a' + (idx + i) % 26);
    *len = testLen;
    testRemaining--;
    return true;
  }
  return false;
}

static void checkTimeouts() {
  uint32_t now = millis();
  uint8_t n = outstanding();
  for (uint8_t i = 0; i < n; i++) {
    uint8_t seq = (uint8_t)(sndBase + i);
    Slot& s = slotOf(seq);
    if (s.acked || !s.sent || s.needSend || now - s.sentAtMs < s.timeoutMs) continue;
    if (s.tries >= kMaxTries) {
      frameDone(seq, false);  // vazgec, pencere ilerlesin
      continue;
    }
    if (arqMode == ARQ_GBN) {
      // Geri don: suresi dolan cerceveden itibaren bekleyen her cerceve yeniden gidecek
      if (!quiet) Serial.printf("   ! zaman asimi #%u -> %u cerceve geri donuluyor\n", seq, (unsigned)(n - i));
      for (uint8_t j = i; j < n; j++) {
        Slot& t = slotOf((uint8_t)(sndBase + j));
        if (!t.acked) t.needSend = true;
      }
      break;
    }
    if (!quiet && arqMode == ARQ_SR) Serial.printf("   ! zaman asimi #%u\n", seq);
    s.needSend = true;  // sw/sr: yalniz bu cerceve
  }
  slideWindow();
}

static void finishTestIfDone() {
  if (!testRunning || testRemaining || qCount || outstanding()) return;
  testRunning = false;
  uint32_t ms = millis() - testStartMs;
  uint32_t ok = arqDelivered - testDeliveredStart;
  uint64_t bits = (uint64_t)ok * testLen * 8;
  Serial.printf("== TEST BITTI (%s, pencere %u, %u B yuk, %u cip/s, kayip %%%u) ==\n", kModeNames[arqMode],
                windowSize(), testLen, (unsigned)vlc::phy::chipRate(), lossPercent);
  Serial.printf("   %u/%u cerceve onaylandi, %u basarisiz, %u yeniden gonderim\n", (unsigned)ok, (unsigned)testCount,
                (unsigned)(arqFailed - testFailedStart), (unsigned)(arqRetrans - testRetransStart));
  Serial.printf("   sure %u ms, faydali veri hizi %u bit/s\n", (unsigned)ms, (unsigned)(ms ? bits * 1000 / ms : 0));
  if (logMode) {
    Serial.printf("@TEST,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%s\n", kModeNames[arqMode], windowSize(), testLen,
                  (unsigned)vlc::phy::chipRate(), fec ? 1 : 0, lossPercent, (unsigned)testCount, (unsigned)ok,
                  (unsigned)(arqFailed - testFailedStart), (unsigned)(arqRetrans - testRetransStart), (unsigned)ms,
                  (unsigned)(ms ? bits * 1000 / ms : 0), kModNames[mod]);
  }
}

// Gonderici bosken bir sonraki isi secer: once ACK, sonra tekrar, sonra yeni cerceve.
static void serviceTx() {
  if (arqMode != ARQ_NONE) checkTimeouts();
  finishTestIfDone();
  if (vlc::phy::txBusy()) return;

  if (ackCount) {
    if (sendFrame(vlc::kTypeAck, ackQueue[ackHead], nullptr, 0)) {
      ackHead = (ackHead + 1) % kAckQueueLen;
      ackCount--;
    }
    return;
  }

  if (berTxActive) {
    serviceBerTx();
    return;
  }

  if (arqMode == ARQ_NONE) {  // onaysiz: siradakini gonder, beklemeden unut
    Slot& s = slotOf(sndNext);
    uint8_t len;
    if (nextPayload(s.data, &len)) {
      s.len = len;
      s.tries = 0;
      transmitSlot(sndNext);
      sndNext++;
      sndBase = sndNext;
    }
    return;
  }

  uint8_t n = outstanding();
  for (uint8_t i = 0; i < n; i++) {
    uint8_t seq = (uint8_t)(sndBase + i);
    if (slotOf(seq).needSend) {
      transmitSlot(seq);
      return;
    }
  }

  if (n < windowSize()) {
    Slot& s = slotOf(sndNext);
    uint8_t len;
    if (nextPayload(s.data, &len)) {
      s.len = len;
      s.acked = s.needSend = s.sent = false;
      s.tries = 0;
      uint8_t seq = sndNext++;
      transmitSlot(seq);
    }
  }
}

static void onAck(uint8_t a) {
  uint8_t n = outstanding();
  uint8_t off = seqDiff(a, sndBase);
  if (off >= n) return;  // pencere disi: gec gelen / eski ACK
  if (arqMode == ARQ_SR) {
    if (!slotOf(a).acked) frameDone(a, true);
  } else {
    for (uint8_t i = 0; i <= off; i++) {  // toplu ACK: tabandan a'ya kadar hepsi
      uint8_t seq = (uint8_t)(sndBase + i);
      if (!slotOf(seq).acked) frameDone(seq, true);
    }
  }
  slideWindow();
}

// ================================================================ Alici mantigi
static void deliver(uint8_t seq, const uint8_t* data, uint8_t len) {
  rxDelivered++;
  if (logMode) {
    static const char kHex[] = "0123456789ABCDEF";
    char out[2 * vlc::kMaxPayload + 1];
    for (uint8_t i = 0; i < len; i++) {
      out[2 * i] = kHex[data[i] >> 4];
      out[2 * i + 1] = kHex[data[i] & 15];
    }
    out[2 * len] = 0;
    Serial.printf("@RX,%u,%u,%s\n", seq, len, out);
  }
  if (quiet) return;
  Serial.printf("<- ALINDI #%u (%u B, cip %u us", seq, len, (unsigned)rx.chipUs());
  if (fec) Serial.printf(", %u duzeltme", rx.frame().corrected());
  Serial.print("): ");
  Serial.write(data, len);
  Serial.println();
}

static void onData(const vlc::FrameReceiver& f) {
  uint8_t seq = f.seq();
  if (arqMode == ARQ_NONE) {
    deliver(seq, f.payload(), f.length());
    return;
  }
  if (!rxSynced) {  // ilk cerceve oturumu baslatir
    rxSynced = true;
    rcvBase = seq;
    memset(rcvHave, 0, sizeof(rcvHave));
  }
  uint8_t ahead = seqDiff(seq, rcvBase);
  uint8_t behind = seqDiff(rcvBase, seq);
  bool recent = behind >= 1 && behind <= kMaxWindow;  // yakin zamanda teslim edilmis

  if (arqMode == ARQ_SR) {
    if (ahead >= kMaxWindow && !recent) {  // cok uzak: karsi taraf yeniden baslamis
      rcvBase = seq;
      memset(rcvHave, 0, sizeof(rcvHave));
      ahead = 0;
    }
    if (ahead < kMaxWindow) {
      uint8_t k = seq % kMaxWindow;
      if (!rcvHave[k]) {
        if (ahead) rxOutOfOrder++;  // tamponlanir, eksik gelince sirayla teslim edilir
        rcvHave[k] = true;
        rcvLen[k] = f.length();
        memcpy(rcvBuf[k], f.payload(), f.length());
      } else {
        rxDuplicates++;
      }
      queueAck(seq);
      while (rcvHave[rcvBase % kMaxWindow]) {
        uint8_t j = rcvBase % kMaxWindow;
        deliver(rcvBase, rcvBuf[j], rcvLen[j]);
        rcvHave[j] = false;
        rcvBase++;
      }
    } else {  // zaten teslim edilmis: ACK kaybolmus, tekrar onayla
      rxDuplicates++;
      queueAck(seq);
    }
    return;
  }

  // Stop-and-Wait ve Go-Back-N: yalniz beklenen cerceve kabul edilir
  if (ahead == 0) {
    deliver(seq, f.payload(), f.length());
    rcvBase++;
    queueAck(seq);
  } else if (recent) {
    rxDuplicates++;
    if (!quiet) Serial.printf("<- #%u tekrar geldi, yeniden onaylaniyor\n", seq);
    queueAck((uint8_t)(rcvBase - 1));
  } else if (ahead < kMaxWindow) {
    rxOutOfOrder++;  // arada kayip var: at, son sirali cerceveyi onayla
    queueAck((uint8_t)(rcvBase - 1));
  } else {  // cok uzak: yeniden esitlen
    rcvBase = seq;
    deliver(seq, f.payload(), f.length());
    rcvBase++;
    queueAck(seq);
  }
}

// ================================================================ Komutlar
static void printInfo() {
  Serial.println("== VLC dugumu ==");
  Serial.printf("LED pini: %d, alici dijital: %d, alici analog: %d\n", PIN_LED_TX, PIN_RX_DIGITAL, PIN_RX_ANALOG);
  Serial.printf("Cip hizi: %u cip/s, modulasyon: %s, FEC: %s, ARQ: %s (pencere %u), en buyuk yuk: %d B\n",
                (unsigned)vlc::phy::chipRate(), kModNames[mod], fec ? "acik" : "kapali", kModeNames[arqMode],
                windowSize(), vlc::kMaxPayload);
}

static void printStats() {
  Serial.printf("Gonderilen cerceve: %u | Alinan OK: %u, CRC hatali: %u, baslik hatali: %u\n", (unsigned)txFrames,
                (unsigned)rxOk, (unsigned)rxBadCrc, (unsigned)rxBadHeader);
  Serial.printf("Alici kenar: %u, dijital seviye: %d, analog (D34): %u mV, zamanlayici tik: %u\n",
                (unsigned)vlc::phy::rxEdges(), digitalRead(PIN_RX_DIGITAL),
                (unsigned)analogReadMilliVolts(PIN_RX_ANALOG), (unsigned)vlc::phy::txTicks());
  Serial.printf("Senkron kaybi: %u, Manchester ihlali: %u, kuyruk tasmasi: %u\n", (unsigned)rx.syncLosses,
                (unsigned)rx.violations, (unsigned)vlc::phy::rxOverflows());
  Serial.printf("ARQ %s (pencere %u): onaylanan %u, yeniden gonderim %u, basarisiz %u, ort. sure %u ms\n",
                kModeNames[arqMode], windowSize(), (unsigned)arqDelivered, (unsigned)arqRetrans, (unsigned)arqFailed,
                (unsigned)(arqDelivered ? arqRttSumMs / arqDelivered : 0));
  Serial.printf("Alici: teslim %u, tekrar %u, sira disi %u, yapay kayip %u (%%%u)\n", (unsigned)rxDelivered,
                (unsigned)rxDuplicates, (unsigned)rxOutOfOrder, (unsigned)rxDropped, (unsigned)lossPercent);
}

static void enqueueBytes(const uint8_t* data, size_t n) {
  if (qCount == kQueueLen) {
    Serial.println(logMode ? "@DOLU" : "Kuyruk dolu, mesaj atildi");
    return;
  }
  if (n > vlc::kMaxPayload) {
    Serial.printf("Uyari: mesaj %u bayt, ilk %d bayt gonderiliyor\n", (unsigned)n, vlc::kMaxPayload);
    n = vlc::kMaxPayload;
  }
  OutMsg& m = outQueue[(qHead + qCount) % kQueueLen];
  memcpy(m.data, data, n);
  m.len = (uint8_t)n;
  qCount++;
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// "/hex 48656C6C6F" -> ikili yuk. Hatali girdide hicbir sey gonderilmez.
static void enqueueHex(const String& hex) {
  size_t n = hex.length();
  if (n == 0 || n % 2 || n / 2 > vlc::kMaxPayload) {
    if (logMode) {
      Serial.println("@HATA,hex");
    } else {
      Serial.printf("Kullanim: /hex <cift sayida onaltilik hane, en fazla %d bayt>\n", vlc::kMaxPayload);
    }
    return;
  }
  uint8_t buf[vlc::kMaxPayload];
  for (size_t i = 0; i < n / 2; i++) {
    int hi = hexVal(hex[2 * i]), lo = hexVal(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      Serial.println(logMode ? "@HATA,hex" : "Gecersiz onaltilik hane");
      return;
    }
    buf[i] = (uint8_t)(hi << 4 | lo);
  }
  enqueueBytes(buf, n / 2);
}

static void setMode(ArqMode m) {
  resetArq();
  arqMode = m;
  Serial.printf("ARQ: %s, pencere %u (sayaclar sifirlandi; karsi kartta da ayni modu secin)\n", kModeNames[m],
                windowSize());
}

static void handleCommand(const String& cmd) {
  if (!cmd.length()) return;
  if (cmd[0] != '/') {
    enqueueBytes((const uint8_t*)cmd.c_str(), cmd.length());
  } else if (cmd.startsWith("/hex ")) {
    String h = cmd.substring(5);
    h.trim();
    enqueueHex(h);
  } else if (cmd == "/info") {
    printInfo();
  } else if (cmd.startsWith("/nisan ")) {
    aimMode = cmd.substring(7).toInt() != 0;
    pinMode(2, OUTPUT);
    digitalWrite(2, LOW);
    Serial.printf("Nisan gostergesi %s (karttaki LED = isik esigi asiyor)\n", aimMode ? "acik" : "kapali");
  } else if (cmd == "/esik") {
    // Karsilastirici esigi (trimpot ayari icin): D35 ve D34 ortalamasi
    uint32_t e = 0, a = 0;
    for (int i = 0; i < 32; i++) {
      e += analogReadMilliVolts(PIN_THRESHOLD);
      a += analogReadMilliVolts(PIN_RX_ANALOG);
    }
    Serial.printf("@ESIK,%u,%u,%d\n", (unsigned)(e / 32), (unsigned)(a / 32), digitalRead(PIN_RX_DIGITAL));
  } else if (cmd == "/stat") {
    printStats();
  } else if (cmd == "/selftest") {
    vlc::runSelfTest(Serial);
  } else if (cmd == "/arq sw") {
    setMode(ARQ_SW);
  } else if (cmd == "/arq gbn") {
    setMode(ARQ_GBN);
  } else if (cmd == "/arq sr") {
    setMode(ARQ_SR);
  } else if (cmd == "/arq yok") {
    setMode(ARQ_NONE);
  } else if (cmd.startsWith("/pencere ")) {
    int n = cmd.substring(9).toInt();
    if (n < 1 || n > kMaxWindow || outstanding()) {
      Serial.printf("Gecersiz (1..%u, bekleyen cerceve yokken)\n", kMaxWindow);
    } else {
      windowCfg = (uint8_t)n;
      Serial.printf("Pencere: %u%s\n", windowCfg, arqMode == ARQ_SW ? " (sw modunda pencere hep 1)" : "");
    }
  } else if (cmd.startsWith("/test ")) {
    String args = cmd.substring(6);
    args.trim();
    int sp = args.indexOf(' ');
    int n = args.toInt();
    int len = sp > 0 ? args.substring(sp + 1).toInt() : 32;
    if (n < 1 || len < 8 || len > vlc::kMaxPayload || testRunning) {
      Serial.printf("Kullanim: /test <adet> [boyut 8..%u]\n", vlc::kMaxPayload);
      return;
    }
    testCount = testRemaining = (uint32_t)n;
    testLen = (uint8_t)len;
    testStartMs = millis();
    testDeliveredStart = arqDelivered;
    testFailedStart = arqFailed;
    testRetransStart = arqRetrans;
    testRunning = arqMode != ARQ_NONE;
    Serial.printf("Test basladi: %d cerceve x %d B, %s, pencere %u\n", n, len, kModeNames[arqMode], windowSize());
  } else if (cmd.startsWith("/kayip ")) {
    int pct = cmd.substring(7).toInt();
    lossPercent = (uint8_t)constrain(pct, 0, 100);
    Serial.printf("Yapay kayip: alinan cercevelerin %%%u'i atilacak\n", (unsigned)lossPercent);
  } else if (cmd.startsWith("/log ")) {
    logMode = cmd.substring(5).toInt() != 0;
    Serial.printf("Makine kaydi (@ satirlari) %s\n", logMode ? "acik" : "kapali");
  } else if (cmd.startsWith("/ber tx ")) {
    String args = cmd.substring(8);
    args.trim();
    int sp = args.indexOf(' ');
    int n = args.toInt();
    int len = sp > 0 ? args.substring(sp + 1).toInt() : 64;
    if (n < 1 || len < 1 || len > vlc::kMaxPayload || berTxActive) {
      Serial.printf("Kullanim: /ber tx <adet> <boyut 1..%u>\n", vlc::kMaxPayload);
      return;
    }
    berTxCount = berTxRemaining = (uint32_t)n;
    berTxLen = (uint8_t)len;
    berTxSeq = 0;
    berTxStartMs = millis();
    berTxActive = true;
  } else if (cmd.startsWith("/ber rx ")) {
    int len = cmd.substring(8).toInt();
    if (len < 1 || len > vlc::kMaxPayload) {
      Serial.printf("Kullanim: /ber rx <boyut 1..%u>\n", vlc::kMaxPayload);
      return;
    }
    berLen = (uint8_t)len;
    berOk = berBad = berLenErr = berErrBits = berCorrected = 0;
    berBits = 0;
    berNextSeq = 0;
    berHdrStart = rxBadHeader;
    berRx = true;
    Serial.printf("BER alimi basladi (%u B yuk)\n", berLen);
  } else if (cmd == "/ber sonuc") {
    Serial.printf("@BER,%u,%u,%u,%u,%llu,%u,%u\n", (unsigned)berOk, (unsigned)berBad, (unsigned)berLenErr,
                  (unsigned)(rxBadHeader - berHdrStart), (unsigned long long)berBits, (unsigned)berErrBits,
                  (unsigned)berCorrected);
    berRx = false;
  } else if (cmd.startsWith("/adc ")) {
    int n = constrain(cmd.substring(5).toInt(), 10, 5000);
    double sum = 0, sq = 0;
    for (int i = 0; i < n; i++) {
      double v = analogReadMilliVolts(PIN_RX_ANALOG);
      sum += v;
      sq += v * v;
    }
    double mean = sum / n;
    double var = sq / n - mean * mean;
    Serial.printf("@ADC,%d,%.1f,%.2f\n", n, mean, var > 0 ? sqrt(var) : 0.0);
  } else if (cmd.startsWith("/sessiz ")) {
    quiet = cmd.substring(8).toInt() != 0;
    Serial.printf("Sessiz mod %s\n", quiet ? "acik" : "kapali");
  } else if (cmd == "/sifirla") {
    resetArq();
    Serial.println("Sira numaralari ve sayaclar sifirlandi");
  } else if (cmd.startsWith("/isik ")) {
    if (vlc::phy::txBusy()) return;
    digitalWrite(PIN_LED_TX, cmd.substring(6).toInt() ? HIGH : LOW);
    Serial.printf("LED %s (hizalama/test icin)\n", digitalRead(PIN_LED_TX) ? "yanik" : "sonuk");
  } else if (cmd == "/olc") {
    // Tani: alici dijital pinindeki gerilimi ADC2 ile olcer (pin yapilandirmasi bozulur -> ardindan yeniden baslar)
    uint32_t sum = 0;
    for (int i = 0; i < 50; i++) sum += analogReadMilliVolts(PIN_RX_DIGITAL);
    Serial.printf("D%d gerilimi: %u mV (kart yeniden baslatiliyor)\n", PIN_RX_DIGITAL, (unsigned)(sum / 50));
    Serial.flush();
    delay(100);
    ESP.restart();
  } else if (cmd.startsWith("/mod ")) {
    String m = cmd.substring(5);
    m.trim();
    if (vlc::phy::txBusy()) return;
    if (m == "man" || m == "manchester") {
      mod = vlc::MOD_MANCHESTER;
    } else if (m == "ook") {
      mod = vlc::MOD_OOK;
    } else if (m == "ppm") {
      mod = vlc::MOD_PPM4;
    } else {
      Serial.println("Kullanim: /mod man|ook|ppm");
      return;
    }
    rx.setMod(mod);
    Serial.printf("Modulasyon: %s (karsi kartta da ayni secilmeli)\n", kModNames[mod]);
  } else if (cmd.startsWith("/fec ")) {
    fec = cmd.substring(5).toInt() != 0;
    rx.setFec(fec);
    Serial.printf("FEC %s\n", fec ? "acik" : "kapali");
  } else if (cmd.startsWith("/hiz ")) {
    uint32_t r = (uint32_t)cmd.substring(5).toInt();
    if (vlc::phy::setChipRate(r)) {
      Serial.printf("Cip hizi: %u cip/s\n", (unsigned)r);
    } else {
      Serial.printf("Gecersiz hiz (%u..%u)\n", (unsigned)vlc::phy::kMinChipRate, (unsigned)vlc::phy::kMaxChipRate);
    }
  } else {
    Serial.println("Komutlar: <metin>, /arq sw|gbn|sr|yok, /pencere <n>, /test <adet> [boyut], /kayip <yuzde>, "
                   "/hex <onaltilik>, /sessiz 0|1, /sifirla, /stat, /info, /mod man|ook|ppm, /fec 0|1, /hiz <cip/s>, /isik 1|0, /olc, /selftest");
  }
}

static void pollReceiver() {
  uint8_t level;
  uint32_t dur;
  while (vlc::phy::popPulse(&level, &dur)) {
    vlc::RxResult r = rx.onPulse(level, dur);
    if (r == vlc::RX_FRAME_OK) {
      rxOk++;
      if (lossPercent && esp_random() % 100 < lossPercent) {
        rxDropped++;
        continue;  // kanalda kaybolmus gibi: islenmez, onaylanmaz
      }
      const vlc::FrameReceiver& f = rx.frame();
      if (berRx && f.type() == vlc::kTypeData) {
        berAccount(f, true);
        continue;
      }
      if (f.type() == vlc::kTypeAck) {
        if (arqMode != ARQ_NONE) onAck(f.seq());
      } else if (f.type() == vlc::kTypeData) {
        onData(f);
      }
    } else if (r == vlc::RX_BAD_CRC) {
      rxBadCrc++;
      if (berRx) {
        berAccount(rx.frame(), false);
        continue;
      }
      if (!quiet) Serial.println("<- CRC HATASI (cerceve bozuk geldi)");
    } else if (r == vlc::RX_BAD_HEADER) {
      rxBadHeader++;
    }
  }
}

void setup() {
  Serial.setRxBufferSize(1024);  // dosya aktariminda arka arkaya gelen /hex satirlari icin
  Serial.begin(SERIAL_BAUD);
  delay(500);
  if (!vlc::phy::begin(PIN_LED_TX, PIN_RX_DIGITAL, RX_INVERTED, DEFAULT_CHIP_RATE)) {
    Serial.println("HATA: fiziksel katman baslatilamadi");
  }
  analogSetPinAttenuation(PIN_RX_ANALOG, ADC_11db);
  analogSetPinAttenuation(PIN_THRESHOLD, ADC_11db);
  printInfo();
  vlc::runSelfTest(Serial);
  Serial.println("Hazir. Bir metin yazip Enter'a basin (komut listesi icin /? yazin).");
}

void loop() {
  if (aimMode && !vlc::phy::txBusy()) {
    // Gosterge: karttaki LED (varsa, GPIO2) ve bu kartin verici LED'i
    int s = digitalRead(PIN_RX_DIGITAL);
    digitalWrite(2, s);
    digitalWrite(PIN_LED_TX, s);
  }
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      line.trim();
      handleCommand(line);
      line = "";
    } else if (line.length() < 200) {  // /hex icin 5 + 128 hane
      line += c;
    }
  }
  pollReceiver();
  serviceTx();
}
