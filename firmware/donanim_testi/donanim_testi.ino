// 1. hafta: LED surucu ve fotodiyot on ucunun dogrulanmasi (ESP32, Arduino-ESP32 cekirdegi 3.x veya 4.x)
//
// Ayni sketch'i iki karta da yukleyin. Kart A'da "f 5000" yazin -> LED 5 kHz kare dalga ile
// yanip soner (= 10 kcip/s Manchester onsozundeki darbe uzunlugu). Kart B saniyede bir,
// alicinin gordugu darbe surelerini ve analog seviyeleri yazdirir.
// Kabul olcutu (rapor Tablo 7): darbe sureleri beklenen degere yakin ve kararli olmali.
//
// Komutlar (115200 baud, satir sonu NL):
//   f <Hz>  -> LED'i <Hz> frekansta %50 kare dalgayla sur (ornek: f 5000)
//   on      -> LED surekli yanik
//   off     -> LED sonuk

#define PIN_LED_TX 25
#define PIN_RX_DIGITAL 26
#define PIN_RX_ANALOG 34   // alici analog seviyesi (10k seri direncle)
#define PIN_THRESHOLD 35   // karsilastirici esigi = trimpot orta bacagi (10k seri direncle)

struct PulseStats {
  uint32_t count, minUs, maxUs;
  uint64_t sumUs;
};

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static PulseStats stats[2];    // [0] = dusuk darbeler, [1] = yuksek darbeler
static volatile int64_t lastEdgeUs = 0;
static uint32_t txFreq = 0;
static String line;

static void IRAM_ATTR onEdge() {
  int64_t now = esp_timer_get_time();
  int level = digitalRead(PIN_RX_DIGITAL);  // kenardan SONRAKI seviye
  int ended = !level;                         // biten darbenin seviyesi
  uint32_t dur = (uint32_t)(now - lastEdgeUs);
  lastEdgeUs = now;
  portENTER_CRITICAL_ISR(&mux);
  PulseStats& s = stats[ended];
  s.count++;
  s.sumUs += dur;
  if (dur < s.minUs) s.minUs = dur;
  if (dur > s.maxUs) s.maxUs = dur;
  portEXIT_CRITICAL_ISR(&mux);
}

static void resetStats(PulseStats* copy) {
  portENTER_CRITICAL(&mux);
  for (int i = 0; i < 2; i++) {
    if (copy) {
      copy[i].count = stats[i].count;
      copy[i].sumUs = stats[i].sumUs;
      copy[i].minUs = stats[i].minUs;
      copy[i].maxUs = stats[i].maxUs;
    }
    stats[i].count = 0;
    stats[i].sumUs = 0;
    stats[i].minUs = UINT32_MAX;
    stats[i].maxUs = 0;
  }
  portEXIT_CRITICAL(&mux);
}

static void setLed(int mode, uint32_t freq) {
  ledcDetach(PIN_LED_TX);
  txFreq = 0;
  if (mode == 2 && freq > 0) {
    if (ledcAttach(PIN_LED_TX, freq, 1)) {  // 1 bit cozunurluk, gorev orani 1/2
      ledcWrite(PIN_LED_TX, 1);
      txFreq = freq;
      Serial.printf("LED: %u Hz kare dalga (darbe suresi %u us)\n", (unsigned)freq, (unsigned)(500000u / freq));
    } else {
      Serial.println("LEDC baslatilamadi (frekans destekleniyor mu?)");
    }
    return;
  }
  pinMode(PIN_LED_TX, OUTPUT);
  digitalWrite(PIN_LED_TX, mode == 1 ? HIGH : LOW);
  Serial.println(mode == 1 ? "LED: surekli yanik" : "LED: sonuk");
}

static void handleCommand(String cmd) {
  cmd.trim();
  if (cmd.startsWith("f ")) {
    setLed(2, (uint32_t)cmd.substring(2).toInt());
  } else if (cmd == "on") {
    setLed(1, 0);
  } else if (cmd == "off") {
    setLed(0, 0);
  } else if (cmd.length()) {
    Serial.println("Komutlar: f <Hz>, on, off");
  }
}

static void printAnalog(const char* name, int pin) {
  uint32_t mn = UINT32_MAX, mx = 0;
  uint64_t sum = 0;
  const int n = 200;
  for (int i = 0; i < n; i++) {
    uint32_t mv = analogReadMilliVolts(pin);
    sum += mv;
    if (mv < mn) mn = mv;
    if (mv > mx) mx = mv;
  }
  Serial.printf("  %s: ort %u mV, min %u mV, max %u mV\n", name, (unsigned)(sum / n), (unsigned)mn, (unsigned)mx);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(PIN_RX_DIGITAL, INPUT);
  analogSetPinAttenuation(PIN_RX_ANALOG, ADC_11db);
  analogSetPinAttenuation(PIN_THRESHOLD, ADC_11db);
  resetStats(nullptr);
  lastEdgeUs = esp_timer_get_time();
  attachInterrupt(digitalPinToInterrupt(PIN_RX_DIGITAL), onEdge, CHANGE);
  setLed(0, 0);
  Serial.println("Donanim testi hazir. Komutlar: f <Hz>, on, off");
}

void loop() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      handleCommand(line);
      line = "";
    } else if (line.length() < 60) {
      line += c;
    }
  }

  static uint32_t lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    PulseStats s[2];
    resetStats(s);
    Serial.printf("[TX %u Hz] kenar/s: %u, dijital seviye: %d\n", (unsigned)txFreq, (unsigned)(s[0].count + s[1].count),
                  digitalRead(PIN_RX_DIGITAL));
    const char* names[2] = {"dusuk ", "yuksek"};
    for (int i = 0; i < 2; i++) {
      if (s[i].count) {
        Serial.printf("  %s darbe: ort %u us, min %u us, max %u us (n=%u)\n", names[i],
                      (unsigned)(s[i].sumUs / s[i].count), (unsigned)s[i].minUs, (unsigned)s[i].maxUs, (unsigned)s[i].count);
      }
    }
    printAnalog("alici analog (D34)", PIN_RX_ANALOG);
    printAnalog("esik        (D35)", PIN_THRESHOLD);
  }
}
