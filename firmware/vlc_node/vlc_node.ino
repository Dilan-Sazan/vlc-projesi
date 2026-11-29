// VLC dugum yazilimi (ESP32, Arduino IDE)
//
// Iki karta da ayni sketch yuklenir. Seri pencereye yazilan duz metin bir DATA cercevesi
// olarak isikla gonderilir; karsi kart cerceveyi alip CRC'yi denetler ve metni yazdirir.
//
// ARQ (varsayilan: Stop-and-Wait): alici her saglam DATA cercevesine ayni sira numarali bir
// ACK ile cevap verir. Verici ACK gelene kadar bekler; zaman asiminda cerceveyi yeniden
// gonderir (en fazla kMaxTries deneme). Alici tekrar gelen cerceveyi yazdirmaz, yine onaylar.
//
// Seri port (115200 baud, satir sonu: Yeni Satir / NL):
//   <metin>        -> metni gonder (en fazla 64 bayt)
//   /info          -> ayarlari goster
//   /stat          -> alim/gonderim sayaclari
//   /fec 0|1       -> Hamming(7,4) FEC kapali/acik (iki kartta da ayni olmali)
//   /hiz <cip/s>   -> verici cip hizi (alici hizi onsozden kendisi bulur)
//   /arq sw|yok    -> Stop-and-Wait acik / ARQ'suz (tek atis) gonderim
//   /kayip <yuzde> -> alinan cercevelerin %'sini bilerek at (ARQ denemesi icin kanal kaybi benzetimi)
//   /isik 1|0      -> LED surekli yanik/sonuk (hizalama icin)
//   /olc           -> D26 gerilimini olc (tani; kart yeniden baslar)
//   /selftest      -> protokol oz-testi

#include "config.h"
#include "src/frame.h"
#include "src/manchester.h"
#include "src/phy.h"
#include "src/selftest.h"

static String line;
static vlc::VlcRx rx;
static bool fec = false;
static uint8_t txSeq = 0;
static uint8_t frameBits[vlc::kMaxFrameBytes];

static uint32_t txFrames = 0, rxOk = 0, rxBadCrc = 0, rxBadHeader = 0;

// ---- ARQ (Stop-and-Wait) ----
enum ArqMode : uint8_t { ARQ_NONE = 0, ARQ_SW = 1 };
static ArqMode arqMode = ARQ_SW;
static constexpr uint8_t kMaxTries = 10;
static constexpr uint32_t kTurnaroundMs = 20;  // karsi tarafin ACK'i hazirlamasi + guvenlik payi
static uint8_t lossPercent = 0;                // alici tarafta yapay kayip (yuzde)

struct PendingTx {
  bool active = false;
  uint8_t seq = 0;
  uint8_t len = 0;
  uint8_t data[vlc::kMaxPayload];
  uint8_t tries = 0;
  uint32_t sentAtMs = 0, firstSentAtMs = 0, timeoutMs = 0;
};
static PendingTx pending;

// Onceki mesaj onaylanmadan yazilan satirlar burada bekler
static constexpr int kQueueLen = 8;
static String outQueue[kQueueLen];
static int qHead = 0, qCount = 0;

static int lastDeliveredSeq = -1;  // alici: tekrarlari ayiklamak icin
static uint32_t arqDelivered = 0, arqRetrans = 0, arqFailed = 0, rxDuplicates = 0, rxDropped = 0;
static uint64_t arqRttSumMs = 0;

static void printInfo() {
  Serial.println("== VLC dugumu ==");
  Serial.printf("LED pini: %d, alici dijital: %d, alici analog: %d\n", PIN_LED_TX, PIN_RX_DIGITAL, PIN_RX_ANALOG);
  Serial.printf("Cip hizi: %u cip/s, FEC: %s, en buyuk yuk: %d B\n", (unsigned)vlc::phy::chipRate(),
                fec ? "acik" : "kapali", vlc::kMaxPayload);
}

static void printStats() {
  Serial.printf("Gonderilen: %u | Alinan OK: %u, CRC hatali: %u, baslik hatali: %u\n", (unsigned)txFrames,
                (unsigned)rxOk, (unsigned)rxBadCrc, (unsigned)rxBadHeader);
  Serial.printf("Alici kenar: %u, dijital seviye: %d, analog (D34): %u mV, zamanlayici tik: %u\n",
                (unsigned)vlc::phy::rxEdges(), digitalRead(PIN_RX_DIGITAL), (unsigned)analogReadMilliVolts(PIN_RX_ANALOG),
                (unsigned)vlc::phy::txTicks());
  Serial.printf("Senkron kaybi: %u, Manchester ihlali: %u, kuyruk tasmasi: %u\n", (unsigned)rx.syncLosses,
                (unsigned)rx.violations, (unsigned)vlc::phy::rxOverflows());
  Serial.printf("ARQ (%s): onaylanan %u, yeniden gonderim %u, basarisiz %u, ort. sure %u ms | alinan tekrar %u, "
                "yapay kayip %u (%%%u)\n",
                arqMode == ARQ_SW ? "Stop-and-Wait" : "yok", (unsigned)arqDelivered, (unsigned)arqRetrans,
                (unsigned)arqFailed, (unsigned)(arqDelivered ? arqRttSumMs / arqDelivered : 0), (unsigned)rxDuplicates,
                (unsigned)rxDropped, (unsigned)lossPercent);
}

// Ham cerceve gonderimi; donus: cercevenin havada kalma suresi (ms), hata halinde 0.
static uint32_t sendFrame(uint8_t type, uint8_t seq, const uint8_t* payload, uint8_t len) {
  size_t nbits = vlc::buildFrameBits(type, seq, payload, len, fec, frameBits);
  uint32_t start = millis();
  while (vlc::phy::txBusy() && millis() - start < 1000) delay(1);
  if (!nbits || !vlc::phy::sendBits(frameBits, nbits)) return 0;
  txFrames++;
  return (uint32_t)((vlc::chipCount(nbits) * 1000ull) / vlc::phy::chipRate()) + 1;
}

static uint32_t ackAirtimeMs() {
  size_t ackBits = (vlc::kPreambleLen + 1) * 8 + (vlc::kHeaderLen + 2) * (fec ? 14 : 8);
  return (uint32_t)((vlc::chipCount(ackBits) * 1000ull) / vlc::phy::chipRate()) + 1;
}

static void transmitPending() {
  uint32_t air = sendFrame(vlc::kTypeData, pending.seq, pending.data, pending.len);
  if (!air) {
    Serial.println("Gonderilemedi");
    pending.active = false;
    return;
  }
  pending.tries++;
  pending.sentAtMs = millis();
  if (pending.tries == 1) pending.firstSentAtMs = pending.sentAtMs;
  pending.timeoutMs = air + ackAirtimeMs() + kTurnaroundMs;
  if (pending.tries == 1) {
    Serial.printf("-> GONDERILDI #%u (%u B, ~%u ms): ", pending.seq, pending.len, (unsigned)air);
    Serial.write(pending.data, pending.len);
    Serial.println(arqMode == ARQ_SW ? "  [onay bekleniyor]" : "");
  } else {
    arqRetrans++;
    Serial.printf("   ! zaman asimi -> #%u tekrar gonderildi (deneme %u/%u)\n", pending.seq, pending.tries, kMaxTries);
  }
  if (arqMode == ARQ_NONE) pending.active = false;  // tek atis: onay beklenmez
}

static void startSend(const String& text) {
  size_t len = text.length();
  if (len > vlc::kMaxPayload) {
    Serial.printf("Uyari: mesaj %u bayt, ilk %d bayt gonderiliyor\n", (unsigned)len, vlc::kMaxPayload);
    len = vlc::kMaxPayload;
  }
  pending.active = true;
  pending.seq = txSeq++;
  pending.len = (uint8_t)len;
  memcpy(pending.data, text.c_str(), len);
  pending.tries = 0;
  transmitPending();
}

static void sendText(const String& text) {
  if (pending.active || qCount) {
    if (qCount == kQueueLen) {
      Serial.println("Kuyruk dolu, mesaj atildi");
      return;
    }
    outQueue[(qHead + qCount) % kQueueLen] = text;
    qCount++;
    Serial.printf("(kuyrukta %d mesaj; onceki mesajin onayi bekleniyor)\n", qCount);
    return;
  }
  startSend(text);
}

static void serviceArq() {
  if (pending.active && !vlc::phy::txBusy() && millis() - pending.sentAtMs >= pending.timeoutMs) {
    if (pending.tries >= kMaxTries) {
      arqFailed++;
      Serial.printf("   X #%u BASARISIZ: %u denemede onay gelmedi (isik hizali mi?)\n", pending.seq, pending.tries);
      pending.active = false;
    } else {
      transmitPending();
    }
  }
  if (!pending.active && qCount) {
    String next = outQueue[qHead];
    outQueue[qHead] = "";
    qHead = (qHead + 1) % kQueueLen;
    qCount--;
    startSend(next);
  }
}

static void onAck(uint8_t seq) {
  if (!pending.active || seq != pending.seq) return;  // gec gelen / eski ACK
  uint32_t rtt = millis() - pending.firstSentAtMs;
  arqDelivered++;
  arqRttSumMs += rtt;
  Serial.printf("   + ONAY #%u alindi (%u deneme, %u ms)\n", seq, pending.tries, (unsigned)rtt);
  pending.active = false;
}

static void onData(const vlc::FrameReceiver& f) {
  uint8_t seq = f.seq();
  if ((int)seq != lastDeliveredSeq) {
    lastDeliveredSeq = seq;
    Serial.printf("<- ALINDI #%u (%u B, cip %u us", seq, f.length(), (unsigned)rx.sync().chipUs());
    if (fec) Serial.printf(", %u duzeltme", f.corrected());
    Serial.print("): ");
    Serial.write(f.payload(), f.length());
    Serial.println();
  } else {
    rxDuplicates++;
    Serial.printf("<- #%u tekrar geldi (onceki onay kaybolmus), yeniden onaylaniyor\n", seq);
  }
  if (arqMode == ARQ_SW) sendFrame(vlc::kTypeAck, seq, nullptr, 0);
}

static void handleCommand(const String& cmd) {
  if (!cmd.length()) return;
  if (cmd[0] != '/') {
    sendText(cmd);
  } else if (cmd == "/info") {
    printInfo();
  } else if (cmd == "/stat") {
    printStats();
  } else if (cmd == "/selftest") {
    vlc::runSelfTest(Serial);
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
  } else if (cmd == "/arq sw") {
    arqMode = ARQ_SW;
    Serial.println("ARQ: Stop-and-Wait");
  } else if (cmd == "/arq yok") {
    arqMode = ARQ_NONE;
    pending.active = false;
    Serial.println("ARQ kapali (tek atis)");
  } else if (cmd.startsWith("/kayip ")) {
    int pct = cmd.substring(7).toInt();
    lossPercent = (uint8_t)constrain(pct, 0, 100);
    Serial.printf("Yapay kayip: alinan cercevelerin %%%u'i atilacak\n", (unsigned)lossPercent);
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
    Serial.println("Komutlar: <metin>, /info, /stat, /arq sw|yok, /kayip <yuzde>, /fec 0|1, /hiz <cip/s>, "
                   "/isik 1|0, /olc, /selftest");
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
      if (f.type() == vlc::kTypeAck) {
        onAck(f.seq());
      } else if (f.type() == vlc::kTypeData) {
        onData(f);
      }
    } else if (r == vlc::RX_BAD_CRC) {
      rxBadCrc++;
      Serial.println("<- CRC HATASI (cerceve bozuk geldi)");
    } else if (r == vlc::RX_BAD_HEADER) {
      rxBadHeader++;
    }
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(500);
  if (!vlc::phy::begin(PIN_LED_TX, PIN_RX_DIGITAL, RX_INVERTED, DEFAULT_CHIP_RATE)) {
    Serial.println("HATA: fiziksel katman baslatilamadi");
  }
  analogSetPinAttenuation(PIN_RX_ANALOG, ADC_11db);
  printInfo();
  vlc::runSelfTest(Serial);
  Serial.println("Hazir (ARQ: Stop-and-Wait). Bir metin yazip Enter'a basin.");
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      line.trim();
      handleCommand(line);
      line = "";
    } else if (line.length() < 120) {
      line += c;
    }
  }
  pollReceiver();
  serviceArq();
}
