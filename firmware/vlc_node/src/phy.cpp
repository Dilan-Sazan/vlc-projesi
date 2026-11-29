#include "phy.h"

#include <Arduino.h>

#include "frame.h"
#include "manchester.h"
#include "soc/gpio_struct.h"

namespace vlc {
namespace phy {

namespace {

constexpr uint32_t kTimerHz = 10000000;  // 10 MHz -> 10 kcip/s icin 1000 tik
constexpr size_t kMaxChips = 2 * kMaxFrameBits + 1;
constexpr uint32_t kQueueSize = 4096;  // 2'nin kuvveti; 10 kcip/s'de ~0,4 s tampon
constexpr uint32_t kQueueMask = kQueueSize - 1;

hw_timer_t* timer = nullptr;
uint32_t rate = 0;
uint32_t txMask = 0, rxMask = 0, invert = 0;

uint8_t txChips[kMaxChips];
volatile size_t txLen = 0;
volatile size_t txPos = 0;
volatile bool txActive = false;
volatile bool rxWhileTx = true;

uint32_t queue[kQueueSize];  // bit 31 = seviye, bit 0..30 = sure (us)
volatile uint32_t qHead = 0, qTail = 0;
volatile uint32_t overflows = 0;
volatile uint32_t edges = 0;
volatile uint32_t ticks = 0;
volatile int64_t lastEdgeUs = 0;

void IRAM_ATTR onTick() {
  ticks = ticks + 1;
  if (!txActive) return;
  size_t p = txPos;
  if (p < txLen) {
    if (txChips[p]) {
      GPIO.out_w1ts = txMask;
    } else {
      GPIO.out_w1tc = txMask;
    }
    txPos = p + 1;
  } else {
    GPIO.out_w1tc = txMask;  // bosta hat: LED sonuk
    txActive = false;
  }
}

void IRAM_ATTR onEdge() {
  int64_t now = esp_timer_get_time();
  uint32_t level = (GPIO.in & rxMask) ? 1u : 0u;  // kenardan SONRAKI seviye
  int64_t d = now - lastEdgeUs;
  lastEdgeUs = now;
  edges = edges + 1;
  if (txActive && !rxWhileTx) return;  // yari cift yonlu: kendi isigimiz
  uint32_t ended = (level ^ 1u) ^ invert;
  uint32_t dur = d > 0x7FFFFFFF ? 0x7FFFFFFFu : (uint32_t)d;
  uint32_t h = qHead, next = (h + 1) & kQueueMask;
  if (next == qTail) {
    overflows = overflows + 1;
    return;
  }
  queue[h] = dur | (ended << 31);
  qHead = next;
}

}  // namespace

bool begin(uint8_t txPin, uint8_t rxPin, bool rxInverted, uint32_t chipRate) {
  if (txPin >= 32 || rxPin >= 32) return false;
  txMask = 1u << txPin;
  rxMask = 1u << rxPin;
  invert = rxInverted ? 1u : 0u;

  pinMode(txPin, OUTPUT);
  digitalWrite(txPin, LOW);
  pinMode(rxPin, INPUT_PULLDOWN);  // alici takili degilse hat bosta kalmasin

  lastEdgeUs = esp_timer_get_time();
  attachInterrupt(digitalPinToInterrupt(rxPin), onEdge, CHANGE);

  timer = timerBegin(kTimerHz);
  if (!timer) return false;
  timerAttachInterrupt(timer, onTick);
  return setChipRate(chipRate);
}

bool setChipRate(uint32_t chipRate) {
  if (!timer || txActive || chipRate < kMinChipRate || chipRate > kMaxChipRate) return false;
  timerAlarm(timer, kTimerHz / chipRate, true, 0);
  rate = chipRate;
  return true;
}

uint32_t chipRate() { return rate; }

bool sendBits(const uint8_t* bits, size_t nbits, uint8_t mod) {
  Mod m = (Mod)mod;
  size_t n = slotCount(m, nbits);
  if (txActive || n > kMaxChips) return false;
  for (size_t i = 0; i < n; i++) txChips[i] = slotAt(m, bits, nbits, i);
  txLen = n;
  txPos = 0;
  txActive = true;  // zamanlayici bir sonraki tikte baslar
  return true;
}

bool txBusy() { return txActive; }

void setRxDuringTx(bool enable) { rxWhileTx = enable; }
bool rxDuringTx() { return rxWhileTx; }

bool popPulse(uint8_t* level, uint32_t* durUs) {
  uint32_t t = qTail;
  if (t == qHead) return false;
  uint32_t v = queue[t];
  qTail = (t + 1) & kQueueMask;
  *level = (uint8_t)(v >> 31);
  *durUs = v & 0x7FFFFFFFu;
  return true;
}

uint32_t rxOverflows() { return overflows; }
uint32_t rxEdges() { return edges; }
uint32_t txTicks() { return ticks; }

}  // namespace phy
}  // namespace vlc
