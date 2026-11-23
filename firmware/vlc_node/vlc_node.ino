// VLC dugum yazilimi (ESP32, Arduino IDE)
//
// Su anki durum: protokol cekirdegi (CRC-16, Hamming(7,4), cerceveleme, Manchester alici
// zinciri) hazir ve acilista oz-test ile dogrulaniyor. LED surme (zamanlayici) ve kenar
// yakalama (kesme) katmani bir sonraki adimda eklenecek.
//
// Seri port komutlari (115200 baud, satir sonu: NL):
//   selftest  -> oz-testi yeniden calistir
//   info      -> ayarlari goster

#include "config.h"
#include "src/frame.h"
#include "src/manchester.h"
#include "src/selftest.h"

static String line;

static void printInfo() {
  Serial.println("== VLC dugumu ==");
  Serial.printf("LED pini: %d, alici dijital: %d, alici analog: %d\n", PIN_LED_TX, PIN_RX_DIGITAL, PIN_RX_ANALOG);
  Serial.printf("Cip hizi: %d cip/s, en buyuk yuk: %d B, en uzun cerceve: %u bit\n", DEFAULT_CHIP_RATE,
                vlc::kMaxPayload, (unsigned)vlc::kMaxFrameBits);
}

static void handleCommand(const String& cmd) {
  if (cmd == "selftest") {
    vlc::runSelfTest(Serial);
  } else if (cmd == "info") {
    printInfo();
  } else if (cmd.length()) {
    Serial.println("Bilinmeyen komut. Komutlar: selftest, info");
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(500);
  pinMode(PIN_LED_TX, OUTPUT);
  digitalWrite(PIN_LED_TX, LOW);  // bosta hat: LED sonuk
  pinMode(PIN_RX_DIGITAL, INPUT);
  printInfo();
  vlc::runSelfTest(Serial);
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
}
