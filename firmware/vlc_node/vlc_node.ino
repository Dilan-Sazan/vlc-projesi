// VLC dugum yazilimi (ESP32, Arduino IDE)
//
// Iki karta da ayni sketch yuklenir. Seri pencereye yazilan duz metin bir DATA cercevesi
// olarak isikla gonderilir; karsi kart cerceveyi alip CRC'yi denetler ve metni yazdirir.
//
// Seri port (115200 baud, satir sonu: Yeni Satir / NL):
//   <metin>        -> metni gonder (en fazla 64 bayt)
//   /info          -> ayarlari goster
//   /stat          -> alim/gonderim sayaclari
//   /fec 0|1       -> Hamming(7,4) FEC kapali/acik (iki kartta da ayni olmali)
//   /hiz <cip/s>   -> verici cip hizi (alici hizi onsozden kendisi bulur)
//   /isik 1|0      -> LED surekli yanik/sonuk (hizalama icin)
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
}

static void sendText(const String& text) {
  size_t len = text.length();
  if (len > vlc::kMaxPayload) {
    Serial.printf("Uyari: mesaj %u bayt, ilk %d bayt gonderiliyor\n", (unsigned)len, vlc::kMaxPayload);
    len = vlc::kMaxPayload;
  }
  size_t nbits = vlc::buildFrameBits(vlc::kTypeData, txSeq, (const uint8_t*)text.c_str(), (uint8_t)len, fec, frameBits);
  uint32_t start = millis();
  while (vlc::phy::txBusy() && millis() - start < 1000) delay(1);
  if (!nbits || !vlc::phy::sendBits(frameBits, nbits)) {
    Serial.println("Gonderilemedi");
    return;
  }
  txFrames++;
  unsigned ms = (unsigned)((vlc::chipCount(nbits) * 1000ull) / vlc::phy::chipRate());
  Serial.printf("-> GONDERILDI #%u (%u B, %u bit, ~%u ms): ", txSeq, (unsigned)len, (unsigned)nbits, ms);
  Serial.write((const uint8_t*)text.c_str(), len);
  Serial.println();
  txSeq++;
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
    Serial.println("Komutlar: <metin>, /info, /stat, /fec 0|1, /hiz <cip/s>, /selftest");
  }
}

static void pollReceiver() {
  uint8_t level;
  uint32_t dur;
  while (vlc::phy::popPulse(&level, &dur)) {
    vlc::RxResult r = rx.onPulse(level, dur);
    if (r == vlc::RX_FRAME_OK) {
      rxOk++;
      const vlc::FrameReceiver& f = rx.frame();
      Serial.printf("<- ALINDI #%u (%u B, cip %u us", f.seq(), f.length(), (unsigned)rx.sync().chipUs());
      if (fec) Serial.printf(", %u duzeltme", f.corrected());
      Serial.print("): ");
      Serial.write(f.payload(), f.length());
      Serial.println();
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
  Serial.println("Hazir. Bir metin yazip Enter'a basin.");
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
}
